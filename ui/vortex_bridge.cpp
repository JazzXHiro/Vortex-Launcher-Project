#include "vortex_bridge.h"
#include "library_watch.h"
#include "app_paths.h"
#include "art_swap.h"
#include <sstream>
#include "ea_manager.h"
#include "game_manager.h"
#include "idle_tracker.h"
#include "igdb_manager.h"
#include "json_text.h"
#include "library_facts.h"
#include "metadata_manager.h"
#include "preference_manager.h"
#include "riot_manager.h"
#include "epic_manager.h"
#include "stats_manager.h"
#include "steam_client_internal.h"
#include "steam_manager.h"
#include "secrets.h"
#include "sega_disc.h"
#include "steamgriddb_manager.h"
#include "switch_emulators.h"
#include "trailer_playlist_server.h"
#include "vortex_log.h"

#include <QMetaObject>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScreen>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QTextStream>
#include <QThread>
#include <QtMath>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <QUuid>

#include <functional>
#include <atomic>
#include <memory>
#include <QVersionNumber>
#include <QtWebEngineCore/QWebEngineCookieStore>
#include <QtWebEngineQuick/QQuickWebEngineProfile>

#include <chrono>
#include <algorithm>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <set>
#include <utility>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif

namespace fs = std::filesystem;

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// Base directory owning Images/, local_game_dirs.txt and the caches: the folder
// the executable lives in. Shared with the CLI through app_paths.h so both
// binaries always agree â€” this used to search upward for a folder containing
// "Images", which landed somewhere different depending on the build layout.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
static fs::path resolveBaseDir() {
    return app_data_dir();
}

// Defined with writeInstalledGames(); the constructor's quit handler calls it.
static void writeTrayWatchlist(const fs::path &baseDir,
                               const std::vector<BridgeGame> &games);

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// Constructor
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
VortexBridge::VortexBridge(QObject *parent) : QObject(parent),
    m_baseDir(resolveBaseDir()) {
    startLibraryFacts();
    startProfile();
    init_stats_manager(m_baseDir.string());
    repair_metadata_cache_file();
    m_switch = load_switch_settings();
    m_n3ds   = load_n3ds_settings();
    m_ds     = load_ds_settings();
    m_ps2    = load_ps2_settings();
    m_ps1    = load_ps1_settings();
    m_n64    = load_n64_settings();
    m_nes    = load_nes_settings();
    m_a2600  = load_a2600_settings();
    m_a5200  = load_a5200_settings();
    m_a7800  = load_a7800_settings();
    m_jaguar  = load_jaguar_settings();
    m_genesis = load_genesis_settings();
    m_saturn  = load_saturn_settings();
    m_dreamcast = load_dreamcast_settings();
    m_cdi = load_cdi_settings();
    m_snes   = load_snes_settings();
    m_gb     = load_gb_settings();
    m_gc     = load_gc_settings();
    m_wii    = load_wii_settings();
    m_wiiu   = load_wiiu_settings();
    m_xbox   = load_xbox_settings();
    m_x360   = load_xbox360_settings();
    m_ps3    = load_ps3_settings();
    m_ps4    = load_ps4_settings();
    m_psp    = load_psp_settings();
    m_vita   = load_vita_settings();
    // Mesen plays the SNES too: one set up for the NES before SNES support
    // came is offered for SNES games as well, once.
    if (!snes_settings_exist())
        for (const NesEmulator &e : m_nes.emulators)
            if (e.kind == NesKind::Mesen)
                for (const SnesEmulator &s : identify_snes_emulators(e.exe)) {
                    add_snes_emulator(m_snes, s);
                    vlog::line("SNES", "emulator taken from the NES list: " + s.brand +
                                           " " + s.version + " -- " + s.exe.u8string());
                    save_snes_settings(m_snes);
                }
    // Mesen and RetroArch play the Game Boy too: the ones set up for another
    // console before Game Boy support came are offered for Game Boy games as
    // well, once (RetroArch with each Game Boy core it has).
    if (!gb_settings_exist()) {
        std::vector<fs::path> exes;
        // The lists spell one exe more than one way ("D:/x\\retroarch.exe").
        const auto take = [&exes](const fs::path &exe) {
            const fs::path tidy = fs::path(exe).make_preferred().lexically_normal();
            for (const fs::path &have : exes)
                if (QString::fromStdWString(have.wstring())
                        .compare(QString::fromStdWString(tidy.wstring()), Qt::CaseInsensitive) == 0)
                    return;
            exes.push_back(tidy);
        };
        for (const NesEmulator &e : m_nes.emulators)   take(e.exe);
        for (const SnesEmulator &e : m_snes.emulators) take(e.exe);
        for (const DsEmulator &e : m_ds.emulators)     take(e.exe);
        for (const Ps1Emulator &e : m_ps1.emulators)   take(e.exe);
        for (const Ps2Emulator &e : m_ps2.emulators)   take(e.exe);
        for (const N64Emulator &e : m_n64.emulators)   take(e.exe);
        for (const GcEmulator &e : m_gc.emulators)     take(e.exe);
        bool any = false;
        for (const fs::path &exe : exes)
            for (const GbEmulator &g : identify_gb_emulators(exe)) {
                add_gb_emulator(m_gb, g);
                vlog::line("Game Boy", "emulator taken from another console's list: " + g.brand +
                                           " " + g.version + " -- " + g.exe.u8string());
                any = true;
            }
        if (any)
            save_gb_settings(m_gb);
    }
    // RetroArch plays the Atari 2600 too: one set up for another console is
    // offered for Atari 2600 games as well when it has the Stella core, once.
    if (!a2600_settings_exist()) {
        std::vector<fs::path> exes;
        for (const NesEmulator &e : m_nes.emulators)   exes.push_back(e.exe);
        for (const SnesEmulator &e : m_snes.emulators) exes.push_back(e.exe);
        for (const GbEmulator &e : m_gb.emulators)     exes.push_back(e.exe);
        for (const DsEmulator &e : m_ds.emulators)     exes.push_back(e.exe);
        for (const Ps1Emulator &e : m_ps1.emulators)   exes.push_back(e.exe);
        for (const Ps2Emulator &e : m_ps2.emulators)   exes.push_back(e.exe);
        for (const PspEmulator &e : m_psp.emulators)   exes.push_back(e.exe);
        for (const N64Emulator &e : m_n64.emulators)   exes.push_back(e.exe);
        for (const GcEmulator &e : m_gc.emulators)     exes.push_back(e.exe);
        for (const fs::path &exe : exes) {
            const fs::path tidy = fs::path(exe).make_preferred().lexically_normal();
            for (const A2600Emulator &a : identify_a2600_emulators(tidy)) {
                if (m_a2600.find(a.id))
                    continue;
                add_a2600_emulator(m_a2600, a);
                vlog::line("Atari 2600", "emulator taken from another console's list: " + a.brand +
                                             " " + a.version + " -- " + a.exe.u8string());
                save_a2600_settings(m_a2600);
            }
        }
    }
    // And the Atari 5200, the same way, with the a5200 core.
    if (!a5200_settings_exist()) {
        std::vector<fs::path> exes;
        for (const NesEmulator &e : m_nes.emulators)   exes.push_back(e.exe);
        for (const SnesEmulator &e : m_snes.emulators) exes.push_back(e.exe);
        for (const GbEmulator &e : m_gb.emulators)     exes.push_back(e.exe);
        for (const DsEmulator &e : m_ds.emulators)     exes.push_back(e.exe);
        for (const Ps1Emulator &e : m_ps1.emulators)   exes.push_back(e.exe);
        for (const Ps2Emulator &e : m_ps2.emulators)   exes.push_back(e.exe);
        for (const PspEmulator &e : m_psp.emulators)   exes.push_back(e.exe);
        for (const N64Emulator &e : m_n64.emulators)   exes.push_back(e.exe);
        for (const GcEmulator &e : m_gc.emulators)     exes.push_back(e.exe);
        for (const A2600Emulator &e : m_a2600.emulators) exes.push_back(e.exe);
        for (const fs::path &exe : exes) {
            const fs::path tidy = fs::path(exe).make_preferred().lexically_normal();
            for (const A5200Emulator &a : identify_a5200_emulators(tidy)) {
                if (m_a5200.find(a.id))
                    continue;
                add_a5200_emulator(m_a5200, a);
                vlog::line("Atari 5200", "emulator taken from another console's list: " + a.brand +
                                             " " + a.version + " -- " + a.exe.u8string());
                save_a5200_settings(m_a5200);
            }
        }
    }
    // And the Atari 7800, the same way, with the ProSystem core.
    if (!a7800_settings_exist()) {
        std::vector<fs::path> exes;
        for (const NesEmulator &e : m_nes.emulators)   exes.push_back(e.exe);
        for (const SnesEmulator &e : m_snes.emulators) exes.push_back(e.exe);
        for (const GbEmulator &e : m_gb.emulators)     exes.push_back(e.exe);
        for (const DsEmulator &e : m_ds.emulators)     exes.push_back(e.exe);
        for (const Ps1Emulator &e : m_ps1.emulators)   exes.push_back(e.exe);
        for (const Ps2Emulator &e : m_ps2.emulators)   exes.push_back(e.exe);
        for (const PspEmulator &e : m_psp.emulators)   exes.push_back(e.exe);
        for (const N64Emulator &e : m_n64.emulators)   exes.push_back(e.exe);
        for (const GcEmulator &e : m_gc.emulators)     exes.push_back(e.exe);
        for (const A2600Emulator &e : m_a2600.emulators) exes.push_back(e.exe);
        for (const A5200Emulator &e : m_a5200.emulators) exes.push_back(e.exe);
        for (const fs::path &exe : exes) {
            const fs::path tidy = fs::path(exe).make_preferred().lexically_normal();
            for (const A7800Emulator &a : identify_a7800_emulators(tidy)) {
                if (m_a7800.find(a.id))
                    continue;
                add_a7800_emulator(m_a7800, a);
                vlog::line("Atari 7800", "emulator taken from another console's list: " + a.brand +
                                             " " + a.version + " -- " + a.exe.u8string());
                save_a7800_settings(m_a7800);
            }
        }
    }
    // And the Atari Jaguar, the same way, with the Virtual Jaguar core.
    if (!jaguar_settings_exist()) {
        std::vector<fs::path> exes;
        for (const NesEmulator &e : m_nes.emulators)   exes.push_back(e.exe);
        for (const SnesEmulator &e : m_snes.emulators) exes.push_back(e.exe);
        for (const GbEmulator &e : m_gb.emulators)     exes.push_back(e.exe);
        for (const DsEmulator &e : m_ds.emulators)     exes.push_back(e.exe);
        for (const Ps1Emulator &e : m_ps1.emulators)   exes.push_back(e.exe);
        for (const Ps2Emulator &e : m_ps2.emulators)   exes.push_back(e.exe);
        for (const PspEmulator &e : m_psp.emulators)   exes.push_back(e.exe);
        for (const N64Emulator &e : m_n64.emulators)   exes.push_back(e.exe);
        for (const GcEmulator &e : m_gc.emulators)     exes.push_back(e.exe);
        for (const A2600Emulator &e : m_a2600.emulators) exes.push_back(e.exe);
        for (const A5200Emulator &e : m_a5200.emulators) exes.push_back(e.exe);
        for (const A7800Emulator &e : m_a7800.emulators) exes.push_back(e.exe);
        for (const fs::path &exe : exes) {
            const fs::path tidy = fs::path(exe).make_preferred().lexically_normal();
            for (const JaguarEmulator &a : identify_jaguar_emulators(tidy)) {
                if (m_jaguar.find(a.id))
                    continue;
                add_jaguar_emulator(m_jaguar, a);
                vlog::line("Atari Jaguar", "emulator taken from another console's list: " + a.brand +
                                             " " + a.version + " -- " + a.exe.u8string());
                save_jaguar_settings(m_jaguar);
            }
        }
    }
    // And the Genesis, 32X and Sega CD, the same way, with RetroArch's cores for
    // them. No default is set by it, so the first scan still picks among all of
    // them.
    if (!genesis_settings_exist()) {
        std::vector<fs::path> exes;
        for (const NesEmulator &e : m_nes.emulators)   exes.push_back(e.exe);
        for (const SnesEmulator &e : m_snes.emulators) exes.push_back(e.exe);
        for (const GbEmulator &e : m_gb.emulators)     exes.push_back(e.exe);
        for (const DsEmulator &e : m_ds.emulators)     exes.push_back(e.exe);
        for (const Ps1Emulator &e : m_ps1.emulators)   exes.push_back(e.exe);
        for (const Ps2Emulator &e : m_ps2.emulators)   exes.push_back(e.exe);
        for (const PspEmulator &e : m_psp.emulators)   exes.push_back(e.exe);
        for (const N64Emulator &e : m_n64.emulators)   exes.push_back(e.exe);
        for (const GcEmulator &e : m_gc.emulators)     exes.push_back(e.exe);
        for (const A2600Emulator &e : m_a2600.emulators) exes.push_back(e.exe);
        for (const A5200Emulator &e : m_a5200.emulators) exes.push_back(e.exe);
        for (const A7800Emulator &e : m_a7800.emulators) exes.push_back(e.exe);
        std::vector<GenesisEmulator> taken;
        std::set<fs::path> seen;
        for (const fs::path &exe : exes) {
            const fs::path tidy = fs::path(exe).make_preferred().lexically_normal();
            if (!seen.insert(tidy).second)
                continue;
            for (const GenesisEmulator &g : identify_genesis_emulators(tidy)) {
                if (std::any_of(taken.begin(), taken.end(),
                                [&](const GenesisEmulator &t) { return t.id == g.id; }))
                    continue;
                taken.push_back(g);
                vlog::line("Genesis", "emulator taken from another console's list: " + g.brand +
                                          " " + g.version + " -- " + g.exe.u8string());
            }
        }
        if (!taken.empty()) {
            add_genesis_emulators(m_genesis, taken);
            m_genesis.defaultIds.clear();
            save_genesis_settings(m_genesis);
        }
    }
    // And the Saturn, the same way, with RetroArch's cores for it.
    if (!saturn_settings_exist()) {
        std::vector<fs::path> exes;
        for (const NesEmulator &e : m_nes.emulators)   exes.push_back(e.exe);
        for (const SnesEmulator &e : m_snes.emulators) exes.push_back(e.exe);
        for (const GbEmulator &e : m_gb.emulators)     exes.push_back(e.exe);
        for (const DsEmulator &e : m_ds.emulators)     exes.push_back(e.exe);
        for (const Ps1Emulator &e : m_ps1.emulators)   exes.push_back(e.exe);
        for (const Ps2Emulator &e : m_ps2.emulators)   exes.push_back(e.exe);
        for (const PspEmulator &e : m_psp.emulators)   exes.push_back(e.exe);
        for (const N64Emulator &e : m_n64.emulators)   exes.push_back(e.exe);
        for (const GcEmulator &e : m_gc.emulators)     exes.push_back(e.exe);
        for (const A2600Emulator &e : m_a2600.emulators) exes.push_back(e.exe);
        for (const A5200Emulator &e : m_a5200.emulators) exes.push_back(e.exe);
        for (const A7800Emulator &e : m_a7800.emulators) exes.push_back(e.exe);
        for (const GenesisEmulator &e : m_genesis.emulators) exes.push_back(e.exe);
        std::vector<SaturnEmulator> taken;
        std::set<fs::path> seen;
        for (const fs::path &exe : exes) {
            const fs::path tidy = fs::path(exe).make_preferred().lexically_normal();
            if (!seen.insert(tidy).second)
                continue;
            for (const SaturnEmulator &g : identify_saturn_emulators(tidy)) {
                if (std::any_of(taken.begin(), taken.end(),
                                [&](const SaturnEmulator &t) { return t.id == g.id; }))
                    continue;
                taken.push_back(g);
                vlog::line("Saturn", "emulator taken from another console's list: " + g.brand +
                                          " " + g.version + " -- " + g.exe.u8string());
            }
        }
        if (!taken.empty()) {
            add_saturn_emulators(m_saturn, taken);
            m_saturn.defaultId.clear();
            save_saturn_settings(m_saturn);
        }
    }
    // And the Dreamcast, the same way, with RetroArch's Flycast core.
    if (!dreamcast_settings_exist()) {
        std::vector<fs::path> exes;
        for (const NesEmulator &e : m_nes.emulators)   exes.push_back(e.exe);
        for (const SnesEmulator &e : m_snes.emulators) exes.push_back(e.exe);
        for (const GbEmulator &e : m_gb.emulators)     exes.push_back(e.exe);
        for (const DsEmulator &e : m_ds.emulators)     exes.push_back(e.exe);
        for (const Ps1Emulator &e : m_ps1.emulators)   exes.push_back(e.exe);
        for (const Ps2Emulator &e : m_ps2.emulators)   exes.push_back(e.exe);
        for (const PspEmulator &e : m_psp.emulators)   exes.push_back(e.exe);
        for (const N64Emulator &e : m_n64.emulators)   exes.push_back(e.exe);
        for (const GcEmulator &e : m_gc.emulators)     exes.push_back(e.exe);
        for (const A2600Emulator &e : m_a2600.emulators) exes.push_back(e.exe);
        for (const A5200Emulator &e : m_a5200.emulators) exes.push_back(e.exe);
        for (const A7800Emulator &e : m_a7800.emulators) exes.push_back(e.exe);
        for (const GenesisEmulator &e : m_genesis.emulators) exes.push_back(e.exe);
        for (const SaturnEmulator &e : m_saturn.emulators) exes.push_back(e.exe);
        std::vector<DreamcastEmulator> taken;
        std::set<fs::path> seen;
        for (const fs::path &exe : exes) {
            const fs::path tidy = fs::path(exe).make_preferred().lexically_normal();
            if (!seen.insert(tidy).second)
                continue;
            for (const DreamcastEmulator &g : identify_dreamcast_emulators(tidy)) {
                if (std::any_of(taken.begin(), taken.end(),
                                [&](const DreamcastEmulator &t) { return t.id == g.id; }))
                    continue;
                taken.push_back(g);
                vlog::line("Dreamcast", "emulator taken from another console's list: " + g.brand +
                                          " " + g.version + " -- " + g.exe.u8string());
            }
        }
        if (!taken.empty()) {
            add_dreamcast_emulators(m_dreamcast, taken);
            m_dreamcast.defaultId.clear();
            save_dreamcast_settings(m_dreamcast);
        }
    }
    // And the Philips CD-i, the same way, with RetroArch's cores for it.
    if (!cdi_settings_exist()) {
        std::vector<fs::path> exes;
        for (const NesEmulator &e : m_nes.emulators)   exes.push_back(e.exe);
        for (const SnesEmulator &e : m_snes.emulators) exes.push_back(e.exe);
        for (const GbEmulator &e : m_gb.emulators)     exes.push_back(e.exe);
        for (const DsEmulator &e : m_ds.emulators)     exes.push_back(e.exe);
        for (const Ps1Emulator &e : m_ps1.emulators)   exes.push_back(e.exe);
        for (const Ps2Emulator &e : m_ps2.emulators)   exes.push_back(e.exe);
        for (const PspEmulator &e : m_psp.emulators)   exes.push_back(e.exe);
        for (const N64Emulator &e : m_n64.emulators)   exes.push_back(e.exe);
        for (const GcEmulator &e : m_gc.emulators)     exes.push_back(e.exe);
        for (const A2600Emulator &e : m_a2600.emulators) exes.push_back(e.exe);
        for (const A5200Emulator &e : m_a5200.emulators) exes.push_back(e.exe);
        for (const A7800Emulator &e : m_a7800.emulators) exes.push_back(e.exe);
        for (const GenesisEmulator &e : m_genesis.emulators) exes.push_back(e.exe);
        for (const SaturnEmulator &e : m_saturn.emulators) exes.push_back(e.exe);
        for (const DreamcastEmulator &e : m_dreamcast.emulators) exes.push_back(e.exe);
        std::vector<CdiEmulator> taken;
        std::set<fs::path> seen;
        for (const fs::path &exe : exes) {
            const fs::path tidy = fs::path(exe).make_preferred().lexically_normal();
            if (!seen.insert(tidy).second)
                continue;
            for (const CdiEmulator &g : identify_cdi_emulators(tidy)) {
                if (std::any_of(taken.begin(), taken.end(),
                                [&](const CdiEmulator &t) { return t.id == g.id; }))
                    continue;
                taken.push_back(g);
                vlog::line("CD-i", "emulator taken from another console's list: " + g.brand +
                                          " " + g.version + " -- " + g.exe.u8string());
            }
        }
        if (!taken.empty()) {
            add_cdi_emulators(m_cdi, taken);
            m_cdi.defaultId.clear();
            save_cdi_settings(m_cdi);
        }
    }
    // Dolphin plays the Wii too: one set up for GameCube before Wii support
    // came is offered for Wii games as well, once.
    if (!wii_settings_exist()) {
        for (const GcEmulator &e : m_gc.emulators)
            if (e.kind == GcKind::Dolphin)
                for (const WiiEmulator &w : identify_wii_emulators(e.exe)) {
                    add_wii_emulator(m_wii, w);
                    vlog::line("Wii", "emulator taken from the GameCube list: " + w.brand +
                                          " " + w.version + " -- " + w.exe.u8string());
                }
        save_wii_settings(m_wii);
    }
    // Before the saved lists: loading them applies cached live art.
    loadLiveArtCache();
    loadWishlist();
    loadFavoriteSnapshots();
    loadRemovedGames();
    loadPlayedLedger();
    loadFinished();
    seedPlayedLedgerFromStats();
    backfillPlayedLedgerMetadata();
    loadPlatformGroups();
    loadSettings();
    // Whose owned list to show: the account the Steam client is on. Watched
    // from here on, so switching accounts in Steam switches the list.
    m_steamActiveId = steam_current_steamid();
    m_steamActiveCandidate = m_steamActiveId;
    loadOwnedSteamCache();
    m_steamAccountTimer = new QTimer(this);
    m_steamAccountTimer->setInterval(10 * 1000);
    connect(m_steamAccountTimer, &QTimer::timeout, this, &VortexBridge::pollSteamAccount);
    m_steamAccountTimer->start();
    // New games on Steam or Epic show up without a rescan or a relaunch: the
    // owned lists are asked again every ten minutes and when the window comes
    // back to the front (both inside the ten-minute throttle), and from the
    // Library's refresh button. Only a store with a live sign-in is asked.
    m_ownedRefreshTimer = new QTimer(this);
    m_ownedRefreshTimer->setInterval(10 * 60 * 1000);
    connect(m_ownedRefreshTimer, &QTimer::timeout, this, [this]() {
        refreshOwnedStores(QStringLiteral("timer"), false, true, true);
    });
    m_ownedRefreshTimer->start();
    m_steamOwnedTimeout = new QTimer(this);
    m_steamOwnedTimeout->setSingleShot(true);
    m_steamOwnedTimeout->setInterval(2 * 60 * 1000);   // the page gives up at 90 s itself
    connect(m_steamOwnedTimeout, &QTimer::timeout, this, [this]() {
        setSteamOwnedInFlight(false, QStringLiteral("no report from the store page after 2 min -- "
                                                    "counting the read as over"));
    });
    if (auto *gui = qobject_cast<QGuiApplication *>(QCoreApplication::instance())) {
        connect(gui, &QGuiApplication::applicationStateChanged, this,
                [this](Qt::ApplicationState state) {
                    if (state == Qt::ApplicationActive)
                        refreshOwnedStores(QStringLiteral("window focus"), false, true, true);
                });
    }
    initEpic();
    loadDetailsCache();
    loadUnassignedSessions();
    // The exe path in the Run value follows this install, should it have moved.
    applyStartWithWindows();
    watchForTrayExit();

    LibraryWatch::Callbacks watching;
    watching.runningChanged = [this](std::vector<std::string> dirs) {
        QSet<QString> folders;
        for (const std::string &dir : dirs)
            folders.insert(QString::fromUtf8(dir.c_str()).toLower());
        QMetaObject::invokeMethod(this, [this, folders]() {
            m_watchDirs = folders;
            updateWatchRunning();
        }, Qt::QueuedConnection);
    };
    watching.recorded = [this](std::vector<WatchedSession> sessions) {
        QStringList keys;
        for (const WatchedSession &session : sessions)
            if (!session.key.empty())
                keys << QString::fromStdString(session.key);
        QMetaObject::invokeMethod(this, [this, keys]() {
            queueRecordedRefresh(keys, false);
        }, Qt::QueuedConnection);
    };
    m_watch = std::make_shared<LibraryWatch>();
    m_watch->start(std::move(watching));

    // The details cache saves on a short debounce; whatever is still waiting
    // when the app quits is written now rather than lost.
    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, [this]() {
        stopLibraryWork();
        if (m_appTypesUnsaved > 0)
            saveAppTypes();
        if (m_detailsSaveTimer && m_detailsSaveTimer->isActive()) {
            m_detailsSaveTimer->stop();
            saveDetailsCache();
        }
        // The library the tray is about to watch is the one on screen now,
        // renames and removals included.
        updateWatchlist();

        // Before main() lets the launcher's mutex go and starts the tray: every
        // open session is checkpointed for it, or with no tray to take over,
        // recorded up to now.
        const bool handOver =
            m_runInTray
            && QFileInfo::exists(QCoreApplication::applicationDirPath() + "/VortexTray.exe");
        m_watch->stop(handOver);
        finish_play_sessions(handOver);
    });
}

static std::string trimCopy(std::string value) {
    const char *ws = " \t\r\n\"";
    const size_t first = value.find_first_not_of(ws);
    if (first == std::string::npos) return "";
    const size_t last = value.find_last_not_of(ws);
    return value.substr(first, last - first + 1);
}

// Single location â€” baseDir is the executable's own folder. There used to be a
// second "beside the exe" fallback here; reading two files merged their contents
// and writing updated both, which let separate copies drift out of sync.
static std::vector<fs::path> localGameConfigPaths(const fs::path &baseDir) {
    return { baseDir / "local_game_dirs.txt" };
}

static std::vector<fs::path> readLocalGameDirectories(const fs::path &baseDir) {
    std::vector<fs::path> dirs;

    for (const fs::path &configPath : localGameConfigPaths(baseDir)) {
        if (!fs::exists(configPath)) continue;

        std::ifstream file(configPath);
        std::string line;
        while (std::getline(file, line)) {
            line = trimCopy(line);
            if (line.empty() || line[0] == '#') continue;

            fs::path dir(line);
            std::error_code ec;
            if (!fs::exists(dir, ec) || !fs::is_directory(dir, ec)) continue;

            fs::path canonical = fs::weakly_canonical(dir, ec);
            if (ec) canonical = fs::absolute(dir, ec);
            if (ec) canonical = dir;

            if (std::find(dirs.begin(), dirs.end(), canonical) == dirs.end())
                dirs.push_back(canonical);
        }
    }

    return dirs;
}

static void writeLocalGameDirectories(const std::vector<fs::path> &dirs,
                                      const fs::path &baseDir) {
    for (const fs::path &configPath : localGameConfigPaths(baseDir)) {
        std::error_code ec;
        fs::create_directories(configPath.parent_path(), ec);

        std::ofstream out(configPath);
        if (!out) continue;

        out << "# Local Game Directories\n";
        for (const fs::path &dir : dirs)
            out << dir.string() << "\n";
    }
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// name_overrides.txt â€” titles the user typed over the scanned ones.
//
// "INSTALL_DIR|NAME", appended to and last-line-wins like exe_cache.txt, with an
// empty NAME putting the scanned title back. Keyed by install directory because
// that is fixed in pass 1, where the name is exactly what is being replaced.
// A pipe rather than exe_cache's '=' because Windows paths may hold '=' but
// never '|', so the first pipe always ends the path whatever the title holds.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
static fs::path nameOverridesPath() {
    return app_data_path("name_overrides.txt");
}

static QString overrideKey(const fs::path &installDir) {
    return QString::fromStdString(installDir.string()).toLower();
}

static QHash<QString, std::string> readNameOverrides() {
    QHash<QString, std::string> overrides;
    std::ifstream file(nameOverridesPath());
    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const size_t pipe = line.find('|');
        if (pipe == std::string::npos || pipe == 0) continue;

        const QString key = overrideKey(fs::path(line.substr(0, pipe)));
        const std::string name = trimCopy(line.substr(pipe + 1));
        if (name.empty())
            overrides.remove(key);
        else
            overrides.insert(key, name);
    }
    return overrides;
}

static bool appendNameOverride(const fs::path &installDir, const std::string &name) {
    const fs::path path = nameOverridesPath();
    const bool fresh = !fs::exists(path);
    std::ofstream out(path, std::ios::app);
    if (!out.is_open()) return false;
    if (fresh)
        out << "# Vortex Name Overrides\n# Format: INSTALL_DIR|NAME (empty NAME = scanned name)\n";
    out << installDir.string() << "|" << name << "\n";
    return static_cast<bool>(out);
}

// One game's IGDB lookup, shared by the scan's pass 2 and renameGame().
//
// A renamed game is searched by the user's title alone -- not by appid, not by
// folder -- since putting a better search term in is the point of renaming, and
// its title is never swapped for IGDB's spelling.
static void resolveIgdb(BridgeGame &bg) {
    IgdbGameInfo info;
    // A Switch, 3DS, DS, PS1, PS2, PS3, PS4, PSP, PS Vita, N64, NES, SNES, Atari 2600, Atari 5200, Atari 7800, Atari Jaguar, Genesis, Sega 32X, Sega CD, Saturn, Dreamcast, CD-i, Game Boy, GBA, GameCube, Wii, Wii U, Xbox or Xbox 360 game's name is often a PC game's too; only the
    // console entry has the right art and metadata.
    const int platform = bg.source == "Switch" ? kIgdbPlatformSwitch
                       : bg.source == "Xbox 360" ? kIgdbPlatformXbox360
                       : bg.source == "PS3"    ? kIgdbPlatformPs3
                       : bg.source == "PS4"    ? kIgdbPlatformPs4
                       : bg.source == "PSP"    ? kIgdbPlatformPsp
                       : bg.source == "PS Vita" ? kIgdbPlatformVita
                       : bg.source == "3DS"    ? kIgdbPlatform3ds
                       : bg.source == "DS"     ? kIgdbPlatformDs
                       : bg.source == "PS2"    ? kIgdbPlatformPs2
                       : bg.source == "PS1"    ? kIgdbPlatformPs1
                       : bg.source == "N64"    ? kIgdbPlatformN64
                       : bg.source == "NES"    ? kIgdbPlatformNes
                       : bg.source == "SNES"   ? kIgdbPlatformSnes
                       : bg.source == "Atari 2600" ? kIgdbPlatformAtari2600
                       : bg.source == "Atari 5200" ? kIgdbPlatformAtari5200
                       : bg.source == "Atari 7800" ? kIgdbPlatformAtari7800
                       : bg.source == "Atari Jaguar" ? kIgdbPlatformJaguar
                       : bg.source == "Genesis" ? kIgdbPlatformGenesis
                       : bg.source == "Sega 32X" ? kIgdbPlatformSega32x
                       : bg.source == "Sega CD" ? kIgdbPlatformSegaCd
                       : bg.source == "Saturn" ? kIgdbPlatformSaturn
                       : bg.source == "Dreamcast" ? kIgdbPlatformDreamcast
                       : bg.source == "CD-i" ? kIgdbPlatformCdi
                       : bg.source == "Game Boy" ? kIgdbPlatformGb
                       : bg.source == "GBA"    ? kIgdbPlatformGba
                       : bg.source == "GameCube" ? kIgdbPlatformGameCube
                       : bg.source == "Wii"    ? kIgdbPlatformWii
                       : bg.source == "Wii U"  ? kIgdbPlatformWiiU
                       : bg.source == "Xbox"   ? kIgdbPlatformXbox
                                               : 0;
    if (!bg.customName.empty())
        info = igdb_resolve_game(bg.name, false, 0, platform);
    else if (bg.source == "Switch" || bg.source == "3DS" || bg.source == "DS" ||
             bg.source == "PS1" || bg.source == "PS2" || bg.source == "N64" ||
             bg.source == "NES" || bg.source == "SNES" || bg.source == "Game Boy" ||
             bg.source == "Atari 2600" || bg.source == "Atari 5200" || bg.source == "Atari 7800" || bg.source == "Atari Jaguar" ||
             is_sega_source(bg.source) || bg.source == "Saturn" || bg.source == "Dreamcast" || bg.source == "CD-i" ||
             bg.source == "GBA" || bg.source == "GameCube" ||
             bg.source == "Wii" || bg.source == "Wii U" || bg.source == "Xbox" ||
             bg.source == "Xbox 360" || bg.source == "PS3" || bg.source == "PS4" ||
             bg.source == "PSP" ||
             bg.source == "PS Vita") {
        info = igdb_resolve_game(bg.scannedName.empty() ? bg.name : bg.scannedName,
                                 false, 0, platform);
        // A DS ROM's file name can be anything; its banner says what it is.
        if (info.id <= 0 && bg.source == "DS" && !bg.dsBannerTitle.empty())
            info = igdb_resolve_game(bg.dsBannerTitle, false, 0, platform);
        // A PS2 disc's serial names it in PCSX2's database, whatever the file is called.
        if (info.id <= 0 && bg.source == "PS2" && !bg.ps2GameTitle.empty())
            info = igdb_resolve_game(bg.ps2GameTitle, false, 0, platform);
        // A PS1 disc's serial names it in DuckStation's database the same way.
        if (info.id <= 0 && bg.source == "PS1" && !bg.ps1GameTitle.empty())
            info = igdb_resolve_game(bg.ps1GameTitle, false, 0, platform);
        // An N64 ROM's header names the game in capitals ("SUPER MARIO 64").
        if (info.id <= 0 && bg.source == "N64" && !bg.n64InternalName.empty())
            info = igdb_resolve_game(bg.n64InternalName, false, 0, platform);
        // An SNES ROM's header names it too, in capitals and often cut short.
        if (info.id <= 0 && bg.source == "SNES" && !bg.snesInternalName.empty())
            info = igdb_resolve_game(bg.snesInternalName, false, 0, platform);
        // A Game Boy or GBA ROM's header names it too, in capitals and cut short.
        if (info.id <= 0 && (bg.source == "Game Boy" || bg.source == "GBA") &&
            !bg.gbInternalName.empty())
            info = igdb_resolve_game(bg.gbInternalName, false, 0, platform);
        // A GameCube disc's id names it in Dolphin's GameTDB list.
        if (info.id <= 0 && bg.source == "GameCube" && !bg.gcGameTitle.empty())
            info = igdb_resolve_game(bg.gcGameTitle, false, 0, platform);
        // A Wii disc's id names it in the same list.
        if (info.id <= 0 && bg.source == "Wii" && !bg.wiiGameTitle.empty())
            info = igdb_resolve_game(bg.wiiGameTitle, false, 0, platform);
        // A Wii U game's meta.xml name, when the name searched was another.
        if (info.id <= 0 && bg.source == "Wii U" && !bg.wiiuTitle.empty() &&
            bg.wiiuTitle != (bg.scannedName.empty() ? bg.name : bg.scannedName))
            info = igdb_resolve_game(bg.wiiuTitle, false, 0, platform);
        // An Xbox disc's XBE names the game, whatever the file is called.
        if (info.id <= 0 && bg.source == "Xbox" && !bg.xboxGameTitle.empty())
            info = igdb_resolve_game(bg.xboxGameTitle, false, 0, platform);
        // An Xbox 360 game's title from Xenia Manager or its package header.
        if (info.id <= 0 && bg.source == "Xbox 360" && !bg.x360GameTitle.empty())
            info = igdb_resolve_game(bg.x360GameTitle, false, 0, platform);
        // A PS3 game's PARAM.SFO title, when the name searched was another.
        if (info.id <= 0 && bg.source == "PS3" && !bg.ps3Title.empty() &&
            bg.ps3Title != (bg.scannedName.empty() ? bg.name : bg.scannedName))
            info = igdb_resolve_game(bg.ps3Title, false, 0, platform);
        // A PSP game's PARAM.SFO title ("TEKKEN 6"), when the name searched was another.
        if (info.id <= 0 && bg.source == "PSP" && !bg.pspTitle.empty() &&
            bg.pspTitle != (bg.scannedName.empty() ? bg.name : bg.scannedName))
            info = igdb_resolve_game(bg.pspTitle, false, 0, platform);
        // A PS Vita game's short title ("DESIRE" for "DESIRE remaster ver.").
        if (info.id <= 0 && bg.source == "PS Vita" && !bg.vitaShortTitle.empty())
            info = igdb_resolve_game(bg.vitaShortTitle, false, 0, platform);
    }
    else if (bg.source == "Steam")
        info = igdb_resolve_game(bg.name, false, bg.appid);
    // A Riot install sits in a patchline folder (...\VALORANT\live), and IGDB
    // matched "live" to Katamari Damacy Rolling Live. Riot's own title instead.
    // An Epic install is searched by Epic's own DisplayName for the same
    // reason: its folder can be a code name ("Calluna" was once one).
    else if (bg.isRiot || bg.source == "Epic")
        info = igdb_resolve_game(bg.scannedName.empty() ? bg.name : bg.scannedName,
                                 true, 0, 0, bg.source == "Epic");
    else
        info = igdb_resolve_game(local_game_title(bg.installDir));

    if (info.id <= 0) {
        // A renamed game that IGDB has no answer for must not keep the id its
        // old title resolved to -- that is the wrong game's metadata.
        if (!bg.customName.empty()) bg.igdb_id = 0;
        return;
    }

    bg.igdb_id = info.id;
    // The canonical IGDB title replaces the folder name for local games. Steam
    // store names are already presentable, so those are left alone rather than
    // swapping in a subtly different spelling under the user mid-scan.
    // Epic's DisplayName is a store title too.
    if (bg.customName.empty() && bg.source != "Steam" && bg.source != "Epic"
        && !info.name.empty())
        bg.name = info.name;
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// Private helpers
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
void VortexBridge::setLoading(bool val) {
    if (m_isLoading != val) {
        m_isLoading = val;
        emit loadingChanged();
    }
}

void VortexBridge::setRecommendationLoading(bool val) {
    if (m_isRecommendationLoading != val) {
        m_isRecommendationLoading = val;
        emit recommendationLoadingChanged();
    }
}

void VortexBridge::setRecommendationStatus(const QString &status) {
    if (m_recommendationStatus != status) {
        m_recommendationStatus = status;
        emit recommendationStatusChanged();
    }
}

// Where older builds downloaded artwork for unowned games. Nothing writes here
// any more -- unowned art loads live by URL -- and removeLegacyCandidateImages()
// deletes what an older build left behind. Still named because rows saved by
// those builds hold file:// paths into it, which applyLiveArtFallback() has to
// recognise to replace.
static fs::path legacyCandidateImagesDir(const fs::path &baseDir) {
    return baseDir / "CandidateImages";
}

static void removeLegacyCandidateImages(const fs::path &baseDir) {
    const fs::path root = legacyCandidateImagesDir(baseDir);
    std::error_code ec;
    if (!fs::exists(root, ec))
        return;

    std::uintmax_t bytes = 0;
    for (auto it = fs::recursive_directory_iterator(root, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        std::error_code sizeEc;
        if (it->is_regular_file(sizeEc)) {
            const std::uintmax_t size = it->file_size(sizeEc);
            if (!sizeEc)
                bytes += size;
        }
    }
    std::error_code removeEc;
    const std::uintmax_t files = fs::remove_all(root, removeEc);
    vlog::line("Artwork", "Deleted the old artwork cache (CandidateImages): " +
                          std::to_string(files) + " entries, " +
                          std::to_string(bytes / (1024 * 1024)) + " MB" +
                          (removeEc ? " -- some files could not be removed" : ""));
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// Where unowned artwork comes from.
//
// Steam's CDN is addressable straight from an appid, with none of the search
// request SteamGridDB needs first, so a pick IGDB linked to Steam gets real
// wide art for a single GET and no API key. IGDB carries the rest: the size
// token in a cover URL can simply be rewritten, same image id, no second call.
// Neither path adds a request to the catalog fetch or a column to the schema.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
static QString steamArtUrl(int appId, const QString &file) {
    return QStringLiteral("https://cdn.cloudflare.steamstatic.com/steam/apps/%1/%2")
               .arg(appId).arg(file);
}

// t_cover_big is 264x374 -- the size the catalog stores, and far too small for
// a banner. t_720p is 1280x720 off the same id. Still portrait-shaped, so
// GameDetails blurs it rather than pretending it is a hero.
static QString igdbHeroUrl(const QString &coverUrl) {
    if (coverUrl.isEmpty())
        return {};

    QString url = coverUrl;
    // cover_of() in igdb_catalog.py writes t_cover_big; t_thumb is accepted too
    // in case an older recommendations.json is still on disk.
    url.replace(QStringLiteral("/t_cover_big/"), QStringLiteral("/t_720p/"));
    url.replace(QStringLiteral("/t_thumb/"), QStringLiteral("/t_720p/"));
    return url == coverUrl ? QString() : url;
}

// Whether a failed artwork request is the server answering "nothing here", as
// opposed to never reaching it. A 200 with no body counts as an answer.
static bool isDefinitiveMiss(QNetworkReply::NetworkError error) {
    return error == QNetworkReply::NoError
        || error == QNetworkReply::ContentNotFoundError
        || error == QNetworkReply::ContentAccessDenied
        || error == QNetworkReply::ContentGoneError
        || error == QNetworkReply::ContentOperationNotPermittedError;
}

// Bumped by refreshArtwork() once new art is on disk. The files keep their
// names (grid/grid.png), and QML's pixmap cache goes by URL, so without a new
// URL every card on screen would go on showing the old art until a restart.
// Zero adds nothing. The query is dropped again by QUrl::toLocalFile(), which
// is all the thumbnail provider and the checks below go by.
static std::atomic<int> g_artUrlRevision{0};

// The same for one image, keyed by its slot folder ("...\Game_img\grid"):
// swapArt() replaces one file, and only that one may reload.
static std::mutex g_slotUrlRevisionMutex;
static QHash<QString, int> g_slotUrlRevisions;

static QString slotRevisionKey(const fs::path &gameDir, const std::string &type) {
    return QString::fromStdString((gameDir / type).string());
}

static int slotUrlRevision(const fs::path &gameDir, const std::string &type) {
    std::lock_guard<std::mutex> lock(g_slotUrlRevisionMutex);
    return g_slotUrlRevisions.value(slotRevisionKey(gameDir, type));
}

static void bumpSlotUrlRevision(const fs::path &gameDir, const std::string &type) {
    std::lock_guard<std::mutex> lock(g_slotUrlRevisionMutex);
    ++g_slotUrlRevisions[slotRevisionKey(gameDir, type)];
}

// Not static: vortex_bridge_epic.cpp finds artwork the same way.
QString findImagePath(const fs::path &gameDir, const std::string &type) {
    for (const std::string &ext : {".jpg", ".png", ".jpeg"}) {
        fs::path full = gameDir / type / (type + ext);
        if (fs::exists(full)) {
            // QUrl::fromLocalFile() escapes the URL-significant characters
            // that steamgriddb_image_folder_name() leaves alone because Windows
            // permits them in filenames: '#' would otherwise open a fragment and
            // '%' would read as an escape, truncating the path QML receives.
            // ('?' never reaches here -- the sanitizer already turned it into
            // '_'.)
            //
            // Non-ASCII is a separate concern and needs no escaping: toString()
            // emits it verbatim. What it does need is a UTF-8 process code page,
            // or .string() below and QString::fromStdString() disagree about the
            // encoding and the path stops matching the directory on disk. See
            // vortex.manifest.
            QString abs = QString::fromStdString(fs::absolute(full).string());
            QString url = QUrl::fromLocalFile(abs).toString();
            const int revision = g_artUrlRevision.load();
            const int slotRevision = slotUrlRevision(gameDir, type);
            if (revision > 0 || slotRevision > 0)
                url += QStringLiteral("?r=%1.%2").arg(revision).arg(slotRevision);
            return url;
        }
    }
    return "";
}

// Leading and trailing spaces off one pipe-separated field.
static std::string trimmed(const std::string &text) {
    const size_t first = text.find_first_not_of(" \t");
    if (first == std::string::npos) return std::string();
    const size_t last = text.find_last_not_of(" \t");
    return text.substr(first, last - first + 1);
}

static QString getLastPlayedDate(const std::string &gameKey,
                                 const fs::path &baseDir) {
    std::ifstream file(baseDir / "playtime_sessions.log");
    if (!file.is_open()) return "Never";
    // The key is the first field of
    // "KEY | NAME | SECONDS | START | END | IDLE", so it is matched as a prefix
    // rather than searched for anywhere in the line -- a plain find() makes
    // "igdb_1877" match every "igdb_18770" session too.
    //
    // The end date is found by counting from the END of the line, not from the
    // start and not by taking the last pipe outright.
    //
    // Taking the last pipe was right until idle was appended behind the dates,
    // after which it returned the idle seconds -- which parseDateToEpoch scores
    // as "Never", and the Played tab then sorts on. Counting from the start
    // instead would have traded that for a different break: a game whose NAME
    // contains a pipe shifts every field along, and the old reading was immune
    // to that.
    //
    // So: the trailing field is idle when it is a plain integer, and the end
    // date sits one before it; otherwise the line predates idle and the end
    // date is last. Dates always carry '-' and ':', so the two never look alike.
    const std::string prefix = gameKey + " |";
    std::string line, lastDate = "Never";
    while (std::getline(file, line)) {
        if (line.empty() || line[0] == '#') continue;
        if (line.compare(0, prefix.size(), prefix) != 0) continue;

        std::vector<std::string> fields;
        for (size_t start = 0; start <= line.size();) {
            const size_t pipe = line.find('|', start);
            const size_t end  = pipe == std::string::npos ? line.size() : pipe;
            fields.push_back(trimmed(line.substr(start, end - start)));
            if (pipe == std::string::npos) break;
            start = pipe + 1;
        }
        if (fields.size() < 5) continue;

        const std::string &last = fields.back();
        const bool trailingIdle =
            !last.empty() && last.find_first_not_of("0123456789") == std::string::npos;

        const size_t dateAt = fields.size() - (trailingIdle ? 2 : 1);
        if (dateAt < 4) continue;   // not enough fields ahead of it to be a session

        // "2026-04-28 Tue 19:40:00" -> "2026-04-28"
        if (fields[dateAt].size() >= 10)
            lastDate = fields[dateAt].substr(0, 10);
    }
    return QString::fromStdString(lastDate);
}

// "YYYY-MM-DD" (what getLastPlayedDate returns) as a Unix timestamp, or 0 for
// "Never" and anything unparseable.
//
// Day granularity, deliberately: the sessions log stores formatted local time
// and the only consumer is the Played tab's ordering, where the total playtime
// breaks same-day ties. Reconstructing the exact second would mean parsing the
// log's "%Y-%m-%d %a %H:%M:%S" back through the locale it was written in.
static long long parseDateToEpoch(const QString &date) {
    const QDate parsed = QDate::fromString(date, QStringLiteral("yyyy-MM-dd"));
    if (!parsed.isValid())
        return 0;
    return QDateTime(parsed, QTime(0, 0)).toSecsSinceEpoch();
}

// Human-readable total, shared by the live rows and by the ledger entries seeded
// straight out of playtime_stats.txt -- two spellings of the same figure on the
// same screen is exactly the kind of thing that reads as a bug.
// Hours and minutes rather than decimal hours -- "15.7 Hours" reads like a
// broken clock at a glance, even though the .7 was only ever seven tenths.
QString formatPlaytimeLabel(long long seconds) {
    if (seconds <= 0)
        return QStringLiteral("0m");
    const long long mins = std::max(1LL, seconds / 60);
    if (mins < 60)
        return QString::number(mins) + "m";
    return QString::number(mins / 60) + "h " + QString::number(mins % 60) + "m";
}

// Builds the playtime key string the same way the CLI does. Not static:
// vortex_bridge_epic.cpp files Epic's playtime under the same keys.
std::string makePtKey(const BridgeGame &bg) {
    if (bg.igdb_id > 0)
        return "igdb_" + std::to_string(bg.igdb_id);
    if (bg.source == "Steam")
        return "steam_" + std::to_string(bg.appid);
    if (bg.source == "Epic" && !bg.epicAppName.empty())
        return "epic_" + bg.epicAppName;
    if (bg.source == "Switch" && !bg.switchTitleId.empty())
        return "switch_" + to_lower(bg.switchTitleId);
    if (bg.source == "3DS" && !bg.n3dsTitleId.empty())
        return "3ds_" + to_lower(bg.n3dsTitleId);
    // A DS game is its ROM file: two files (a hack and its game) are two games.
    if (bg.source == "DS" && !bg.gamePath.empty())
        return "ds_" + make_canonical(bg.gamePath.stem().u8string());
    // A PS2 game likewise: each image is its own game.
    if (bg.source == "PS2" && !bg.gamePath.empty())
        return "ps2_" + make_canonical(bg.gamePath.stem().u8string());
    if (bg.source == "PS1" && !bg.gamePath.empty())
        return "ps1_" + make_canonical(bg.gamePath.stem().u8string());
    if (bg.source == "N64" && !bg.gamePath.empty())
        return "n64_" + make_canonical(bg.gamePath.stem().u8string());
    if (bg.source == "NES" && !bg.gamePath.empty())
        return "nes_" + make_canonical(bg.gamePath.stem().u8string());
    if (bg.source == "SNES" && !bg.gamePath.empty())
        return "snes_" + make_canonical(bg.gamePath.stem().u8string());
    if (bg.source == "Atari 2600" && !bg.gamePath.empty())
        return "a2600_" + make_canonical(bg.gamePath.stem().u8string());
    if (bg.source == "Atari 5200" && !bg.gamePath.empty())
        return "a5200_" + make_canonical(bg.gamePath.stem().u8string());
    if (bg.source == "Atari 7800" && !bg.gamePath.empty())
        return "a7800_" + make_canonical(bg.gamePath.stem().u8string());
    if (bg.source == "Atari Jaguar" && !bg.gamePath.empty())
        return "jaguar_" + make_canonical(bg.gamePath.stem().u8string());
    if (is_sega_source(bg.source) && !bg.gamePath.empty())
        return (bg.source == "Sega CD" ? "segacd_" : bg.source == "Sega 32X" ? "sega32x_" : "genesis_")
               + make_canonical(bg.gamePath.stem().u8string());
    // Without the disc number: the .m3u and disc 1 are the same game.
    if (bg.source == "Saturn" && !bg.gamePath.empty())
        return "saturn_" + make_canonical(saturn_set_name(bg.gamePath));
    // The same, and by its folder's name for a "disc.gdi".
    if (bg.source == "Dreamcast" && !bg.gamePath.empty())
        return "dreamcast_" + make_canonical(dreamcast_set_name(bg.gamePath));
    if (bg.source == "CD-i" && !bg.gamePath.empty())
        return "cdi_" + make_canonical(cdi_set_name(bg.gamePath));
    if (bg.source == "Game Boy" && !bg.gamePath.empty())
        return "gb_" + make_canonical(bg.gamePath.stem().u8string());
    if (bg.source == "GBA" && !bg.gamePath.empty())
        return "gba_" + make_canonical(bg.gamePath.stem().u8string());
    // A GameCube game is its game id, whichever disc or file stands for it.
    if (bg.source == "GameCube" && !bg.gcGameId.empty())
        return "gc_" + to_lower(bg.gcGameId);
    if (bg.source == "GameCube" && !bg.gamePath.empty())
        return "gc_" + make_canonical(bg.gamePath.stem().u8string());
    // A Wii game likewise.
    if (bg.source == "Wii" && !bg.wiiGameId.empty())
        return "wii_" + to_lower(bg.wiiGameId);
    if (bg.source == "Wii" && !bg.gamePath.empty())
        return "wii_" + make_canonical(bg.gamePath.stem().u8string());
    // A Wii U game is its title id, whichever folder, archive or image stands for it.
    if (bg.source == "Wii U" && !bg.wiiuTitleId.empty())
        return "wiiu_" + to_lower(bg.wiiuTitleId);
    if (bg.source == "Wii U" && !bg.gamePath.empty())
        return "wiiu_" + make_canonical(bg.gamePath.stem().u8string());
    // An Xbox game is its XBE's title id, whichever image stands for it.
    if (bg.source == "Xbox" && !bg.xboxTitleId.empty())
        return "xbox_" + to_lower(bg.xboxTitleId);
    if (bg.source == "Xbox" && !bg.gamePath.empty())
        return "xbox_" + make_canonical(bg.gamePath.stem().u8string());
    // An Xbox 360 game is its XEX's title id, whichever file stands for it.
    if (bg.source == "Xbox 360" && !bg.x360TitleId.empty())
        return "x360_" + to_lower(bg.x360TitleId);
    if (bg.source == "Xbox 360" && !bg.gamePath.empty())
        return "x360_" + make_canonical(bg.gamePath.stem().u8string());
    // A PS3 game is its serial, whichever folder or image stands for it.
    if (bg.source == "PS3" && !bg.ps3Serial.empty())
        return "ps3_" + to_lower(bg.ps3Serial);
    if (bg.source == "PS3" && !bg.gamePath.empty())
        return "ps3_" + make_canonical(bg.gamePath.filename().u8string());
    // A PS4 game is its title id, whichever folder stands for it.
    if (bg.source == "PS4" && !bg.ps4TitleId.empty())
        return "ps4_" + to_lower(bg.ps4TitleId);
    // A PSP game is its serial, whichever image or file stands for it.
    if (bg.source == "PSP" && !bg.pspSerial.empty())
        return "psp_" + to_lower(bg.pspSerial);
    if (bg.source == "PSP" && !bg.gamePath.empty())
        return "psp_" + make_canonical(bg.gamePath.stem().u8string());
    // A PS Vita game is its title id.
    if (bg.source == "PS Vita" && !bg.vitaTitleId.empty())
        return "vita_" + to_lower(bg.vitaTitleId);
    return "local_" + make_canonical(bg.name);
}

// What tells a DS game apart: the ROM its emulator loaded, else every name
// DeSmuME's window may show it under (the banner title is the one it uses).
static DsGameRef dsRefOf(const BridgeGame &bg) {
    DsGameRef ref;
    ref.names = { bg.name, bg.scannedName, bg.dsBannerTitle,
                  emu::rom_clean_name(bg.gamePath.stem().u8string()) };
    ref.rom   = bg.gamePath;
    return ref;
}

// What tells a PS2 game apart: the image its emulator loaded, else every name
// PCSX2's game window may show it under (GameIndex.yaml's is the one it uses).
static Ps2GameRef ps2RefOf(const BridgeGame &bg) {
    Ps2GameRef ref;
    ref.names = { bg.name, bg.scannedName, bg.ps2GameTitle, bg.ps2GameTitleEn,
                  emu::rom_clean_name(bg.gamePath.stem().u8string()) };
    ref.rom   = bg.gamePath;
    return ref;
}

// What tells a PS1 game apart: the image its emulator loaded, else every name
// DuckStation's window may show it under (gamedb.yaml's is the one it uses).
static Ps1GameRef ps1RefOf(const BridgeGame &bg) {
    Ps1GameRef ref;
    ref.names = { bg.name, bg.scannedName, bg.ps1GameTitle, bg.ps1GameTitleOther,
                  emu::rom_clean_name(bg.gamePath.stem().u8string()) };
    ref.rom   = bg.gamePath;
    return ref;
}

// What tells an N64 game apart: the ROM its emulator loaded, else every name
// it may be shown under (the header's internal name among them).
static N64GameRef n64RefOf(const BridgeGame &bg) {
    N64GameRef ref;
    ref.names = { bg.name, bg.scannedName, bg.n64InternalName,
                  emu::rom_clean_name(bg.gamePath.stem().u8string()) };
    ref.rom   = bg.gamePath;
    return ref;
}

// What tells an NES game apart: the ROM its emulator loaded, else every name
// Mesen's window may show it under (the file name is the one it uses).
static NesGameRef nesRefOf(const BridgeGame &bg) {
    NesGameRef ref;
    ref.names = { bg.name, bg.scannedName,
                  emu::rom_clean_name(bg.gamePath.stem().u8string()) };
    ref.rom   = bg.gamePath;
    return ref;
}

// What tells an Atari 2600 game apart: the ROM its emulator loaded, else
// every name the cartridge in Stella's window title may match.
static A2600GameRef a2600RefOf(const BridgeGame &bg) {
    A2600GameRef ref;
    ref.names = { bg.name, bg.scannedName,
                  emu::rom_clean_name(bg.gamePath.stem().u8string()) };
    ref.rom   = bg.gamePath;
    return ref;
}

// What tells an Atari 5200 game apart: the ROM its emulator loaded. Neither
// emulator's window title names it.
static A5200GameRef a5200RefOf(const BridgeGame &bg) {
    A5200GameRef ref;
    ref.names = { bg.name, bg.scannedName,
                  emu::rom_clean_name(bg.gamePath.stem().u8string()) };
    ref.rom   = bg.gamePath;
    return ref;
}

// What tells an Atari 7800 game apart: the ROM its emulator loaded. Neither
// emulator's window title names it.
static A7800GameRef a7800RefOf(const BridgeGame &bg) {
    A7800GameRef ref;
    ref.names = { bg.name, bg.scannedName,
                  emu::rom_clean_name(bg.gamePath.stem().u8string()) };
    ref.rom   = bg.gamePath;
    return ref;
}

// What SteamGridDB is asked for: a Steam game by its appid, any other by name.
// "Alien vs Predator" alone found the Game Boy's; the Jaguar's is listed as
// "Alien vs. Predator (Atari)".
static SgdbArtRequest artRequestOf(const BridgeGame &bg) {
    SgdbArtRequest request;
    request.name = bg.name;
    if (bg.source == "Steam")
        request.steam_app_id = bg.appid;
    if (bg.source == "Atari Jaguar")
        request.tags = { "Atari Jaguar", "Jaguar", "Atari" };
    return request;
}

// What tells an Atari Jaguar game apart: the ROM its emulator loaded. Neither
// emulator's window title names it.
static JaguarGameRef jaguarRefOf(const BridgeGame &bg) {
    JaguarGameRef ref;
    ref.names = { bg.name, bg.scannedName,
                  emu::rom_clean_name(bg.gamePath.stem().u8string()) };
    ref.rom   = bg.gamePath;
    return ref;
}

// What tells a Genesis, 32X or Sega CD game apart: the ROM or disc its emulator
// loaded, else every name its window may show it under (the header's among
// them).
static GenesisGameRef genesisRefOf(const BridgeGame &bg) {
    GenesisGameRef ref;
    ref.names = { bg.name, bg.scannedName };
    for (const std::string &name : genesis_game_names(bg.gamePath))
        ref.names.push_back(name);
    ref.rom   = bg.gamePath;
    return ref;
}

// What tells a Saturn game apart: any of its discs loaded in an emulator, else
// every name its window may show it under (the header's among them).
static SaturnGameRef saturnRefOf(const BridgeGame &bg) {
    SaturnGameRef ref;
    ref.names = { bg.name, bg.scannedName };
    for (const std::string &name : saturn_game_names(bg.gamePath))
        ref.names.push_back(name);
    ref.rom   = bg.gamePath;
    ref.discs = saturn_game_discs(bg.gamePath);
    return ref;
}

// What tells a Dreamcast game apart: any of its discs loaded in an emulator, else
// every name its window may show it under (the header's among them).
static DreamcastGameRef dreamcastRefOf(const BridgeGame &bg) {
    DreamcastGameRef ref;
    ref.names = { bg.name, bg.scannedName };
    for (const std::string &name : dreamcast_game_names(bg.gamePath))
        ref.names.push_back(name);
    ref.rom   = bg.gamePath;
    ref.discs = dreamcast_game_discs(bg.gamePath);
    return ref;
}

// What tells a CD-i game apart: any of its discs loaded in an emulator, else
// the name its window may show it under.
static CdiGameRef cdiRefOf(const BridgeGame &bg) {
    CdiGameRef ref;
    ref.names = { bg.name, bg.scannedName };
    for (const std::string &name : cdi_game_names(bg.gamePath))
        ref.names.push_back(name);
    ref.rom   = bg.gamePath;
    ref.discs = cdi_game_discs(bg.gamePath);
    return ref;
}

// What tells an SNES game apart: the ROM its emulator loaded, else every name
// its window may show it under (the header's title among them).
static SnesGameRef snesRefOf(const BridgeGame &bg) {
    SnesGameRef ref;
    ref.names = { bg.name, bg.scannedName, bg.snesInternalName,
                  emu::rom_clean_name(bg.gamePath.stem().u8string()) };
    ref.rom   = bg.gamePath;
    return ref;
}

// What tells a Game Boy or GBA game apart: the ROM its emulator loaded, else
// every name its window may show it under (the header's title among them).
static GbGameRef gbRefOf(const BridgeGame &bg) {
    GbGameRef ref;
    ref.names = { bg.name, bg.scannedName, bg.gbInternalName,
                  emu::rom_clean_name(bg.gamePath.stem().u8string()) };
    ref.rom   = bg.gamePath;
    return ref;
}

// What tells a GameCube game apart: its id in Dolphin's window title, else the
// disc its emulator loaded, else every name it may be shown under.
static GcGameRef gcRefOf(const BridgeGame &bg) {
    GcGameRef ref;
    ref.gameId = bg.gcGameId;
    ref.names  = { bg.name, bg.scannedName, bg.gcGameTitle,
                   emu::rom_clean_name(bg.gamePath.stem().u8string()) };
    ref.rom    = bg.gamePath;
    return ref;
}

// And a Wii game, the same way (Dolphin only).
static GcGameRef wiiRefOf(const BridgeGame &bg) {
    GcGameRef ref;
    ref.gameId = bg.wiiGameId;
    ref.names  = { bg.name, bg.scannedName, bg.wiiGameTitle,
                   emu::rom_clean_name(bg.gamePath.stem().u8string()) };
    ref.rom    = bg.gamePath;
    return ref;
}

// And a Wii U game in Cemu: its title id in Cemu's window, else the game it
// was started on.
static WiiUGameRef wiiuRefOf(const BridgeGame &bg) {
    WiiUGameRef ref;
    ref.titleId = bg.wiiuTitleId;
    ref.names   = { bg.name, bg.scannedName, bg.wiiuTitle };
    ref.rom     = bg.gamePath;
    return ref;
}

// What tells an Xbox game apart: the disc in xemu's drive (by its file, else
// its title id). The names are for the log.
static XboxGameRef xboxRefOf(const BridgeGame &bg) {
    XboxGameRef ref;
    ref.titleId = bg.xboxTitleId;
    ref.names   = { bg.name, bg.scannedName, bg.xboxGameTitle,
                    emu::rom_clean_name(bg.gamePath.stem().u8string()) };
    ref.rom     = bg.gamePath;
    return ref;
}

// What tells an Xbox 360 game apart: the title id in Xenia's window, else the
// file it was started on, else every name the window may show it under.
static Xbox360GameRef x360RefOf(const BridgeGame &bg) {
    Xbox360GameRef ref;
    ref.titleId = bg.x360TitleId;
    ref.names   = { bg.name, bg.scannedName, bg.x360GameTitle,
                    emu::rom_clean_name(bg.gamePath.stem().u8string()) };
    for (const std::string &alt : bg.x360AltNames)
        ref.names.push_back(alt);
    ref.rom     = bg.gamePath;
    return ref;
}

// What tells a PS3 game apart: the serial in RPCS3's window, else the game it
// was started on, else every name the window may show it under.
static Ps3GameRef ps3RefOf(const BridgeGame &bg) {
    Ps3GameRef ref;
    ref.serial = bg.ps3Serial;
    ref.names  = { bg.name, bg.scannedName, bg.ps3Title };
    ref.rom    = bg.gamePath;
    return ref;
}

// What tells a PS4 game apart: the title id in shadPS4's window.
static Ps4GameRef ps4RefOf(const BridgeGame &bg) {
    Ps4GameRef ref;
    ref.titleId = bg.ps4TitleId;
    ref.names   = { bg.name };
    ref.rom     = bg.gamePath;
    return ref;
}

// What tells a PS Vita game apart: the title id in Vita3K's window.
static VitaGameRef vitaRefOf(const BridgeGame &bg) {
    VitaGameRef ref;
    ref.titleId = bg.vitaTitleId;
    ref.names   = { bg.name };
    ref.rom     = bg.gamePath;
    return ref;
}

// What tells a PSP game apart: the serial in PPSSPP's window, else the file
// its emulator loaded, else every name the window may show it under.
static PspGameRef pspRefOf(const BridgeGame &bg) {
    PspGameRef ref;
    ref.serial = bg.pspSerial;
    ref.names  = { bg.name, bg.scannedName, bg.pspTitle,
                   emu::rom_clean_name(bg.gamePath.stem().u8string()) };
    ref.rom    = bg.gamePath;
    return ref;
}

// What tells a 3DS game apart in Azahar's window title: every name it may be
// shown under (the SMDH title is the scanned one) and its title id.
static N3dsGameRef n3dsRefOf(const BridgeGame &bg) {
    N3dsGameRef ref;
    ref.titleId = bg.n3dsTitleId;
    ref.names   = { bg.name, bg.scannedName,
                    emu::rom_clean_name(bg.gamePath.stem().u8string()) };
    ref.rom     = bg.gamePath;
    return ref;
}

static QString pathToQString(const fs::path &path) {
    return QString::fromStdString(path.string());
}

// The analytics folder is copied next to the executable by the build (see
// CMakeLists.txt), so there is exactly one place to look. This used to search
// four locations â€” including %USERPROFILE%\Downloads â€” which silently picked up
// whichever stray copy happened to exist first.
static fs::path analyticsDir(const fs::path &baseDir) {
    return baseDir / "analytics";
}

static std::optional<fs::path> existingPath(const fs::path &path) {
    std::error_code ec;
    if (fs::exists(path, ec) && !ec)
        return path;
    return std::nullopt;
}

// Interpreters to try, in order. The bundled one first, then PATH, then
// installations discovered from the registry and from the Python Install
// Manager's shim directory.
//
// The bundled interpreter is what makes the packaged build self-contained: the
// installer ships an embeddable Python with sklearn, numpy and pandas already
// in it, so the recipient never installs Python at all. It is deliberately
// first -- a system Python that happens to be on PATH will not have the
// analytics dependencies, and falling through to it would produce a
// ModuleNotFoundError instead of a working recommender.
//
// On a development machine there is no python/ directory beside the exe, this
// candidate is skipped, and the search below behaves exactly as it always has.
//
// Resolving beyond PATH matters: Python 3.14 installs its shims under
// %LOCALAPPDATA%\Python\bin and relies on that being added to PATH. When it
// isn't, a complete, working install â€” interpreter, sklearn, numpy, pandas â€”
// is invisible to the app, and recommendations silently fall back to a plain
// ranked library.
static QStringList pythonInterpreterCandidates() {
    static const QStringList cached = []() -> QStringList {
        QStringList found;

        auto addIfUsable = [&found](const QString &path) {
            if (path.isEmpty() || found.contains(path)) return;
            if (QFile::exists(path)) found << path;
        };

        // 0. The interpreter the installer put next to the executable.
        addIfUsable(pathToQString(app_data_path("python/python.exe")));

        // 1. Anything already on PATH.
        for (const QString &name : { "python", "python3" })
            addIfUsable(QStandardPaths::findExecutable(name));

        // 2. Registered installations, newest version first. Per-user installs
        //    come before machine-wide ones, matching what "python" would pick.
        const QStringList registryRoots = {
            "HKEY_CURRENT_USER\\SOFTWARE\\Python\\PythonCore",
            "HKEY_LOCAL_MACHINE\\SOFTWARE\\Python\\PythonCore",
            "HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\Python\\PythonCore",
        };

        for (const QString &root : registryRoots) {
            QSettings registry(root, QSettings::NativeFormat);
            QStringList versions = registry.childGroups();

            std::sort(versions.begin(), versions.end(),
                      [](const QString &a, const QString &b) {
                          return QVersionNumber::fromString(a) > QVersionNumber::fromString(b);
                      });

            for (const QString &version : versions) {
                // A registry key's default value is read through "Default".
                const QString installDir =
                    registry.value(version + "/InstallPath/Default").toString();
                if (!installDir.isEmpty())
                    addIfUsable(QDir(installDir).filePath("python.exe"));
            }
        }

        // 3. Python Install Manager shims, whether or not they made it onto PATH.
        const QString localAppData =
            QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
        if (!localAppData.isEmpty())
            addIfUsable(QDir(localAppData).filePath("Python/bin/python.exe"));

        return found;
    }();

    return cached;
}

// Every way we know of to invoke a script, in preference order.
static QList<QPair<QString, QStringList>> pythonCommands(const QStringList &scriptArgs) {
    // -u before the script path: Python block-buffers stdout when it is a
    // pipe, so a long-running script's progress lines would all arrive in one
    // burst when the process exits rather than as the work happens. The
    // catalog fetch runs for several minutes and reports a running count, so
    // buffered output would make it indistinguishable from a hang.
    QList<QPair<QString, QStringList>> commands;
    const QStringList unbuffered = QStringList{ "-u" } + scriptArgs;

    for (const QString &interpreter : pythonInterpreterCandidates())
        commands.append({ interpreter, unbuffered });

    // Last resort: the py launcher resolves installs PATH and the registry miss.
    commands.append({ "py", QStringList{ "-3" } + unbuffered });
    return commands;
}

// Run a Python script and deliver its stdout LINE BY LINE as it arrives.
//
// runPythonScript() waits for the process to exit and then reads everything,
// which is right for a script that finishes in a second and wrong for the
// catalog fetch: that runs for minutes and prints a running count, and a
// progress report delivered after the work finishes is not a progress report.
//
// Returns false on any failure, with the accumulated stderr in `details`.
static bool runPythonScriptStreaming(const fs::path &scriptPath,
                                     const QStringList &extraArgs,
                                     const std::function<void(const QString &)> &onLine,
                                     QString *details,
                                     int timeoutMs) {
    std::error_code ec;
    if (!fs::exists(scriptPath, ec) || ec) {
        if (details) *details = "script not found: " + pathToQString(scriptPath);
        return false;
    }

    const QString script = pathToQString(scriptPath);
    const QString workingDir = pathToQString(scriptPath.parent_path());

    QStringList errors;
    for (const auto &command : pythonCommands(QStringList{ script } + extraArgs)) {
        QProcess process;
        process.setWorkingDirectory(workingDir);

        QString pending;
        QObject::connect(&process, &QProcess::readyReadStandardOutput,
                         [&process, &pending, &onLine]() {
            pending += QString::fromLocal8Bit(process.readAllStandardOutput());

            // Emit only complete lines; a partial one is held until its
            // newline arrives, so a count is never reported half-written.
            int newline;
            while ((newline = pending.indexOf('\n')) >= 0) {
                const QString line = pending.left(newline).trimmed();
                pending.remove(0, newline + 1);
                if (!line.isEmpty() && onLine) onLine(line);
            }
        });

        process.start(command.first, command.second);

        if (!process.waitForStarted(5000)) {
            errors << command.first + ": " + process.errorString();
            continue;
        }

        // Pump the event loop for this thread so readyReadStandardOutput
        // fires while we wait, rather than only at exit.
        QElapsedTimer elapsed;
        elapsed.start();
        bool finished = false;
        while (elapsed.elapsed() < timeoutMs) {
            if (process.waitForFinished(200)) { finished = true; break; }
            if (process.state() == QProcess::NotRunning) { finished = true; break; }
        }

        if (!finished) {
            process.kill();
            process.waitForFinished(3000);
            errors << command.first + ": timed out";
            continue;
        }

        if (!pending.trimmed().isEmpty() && onLine)
            onLine(pending.trimmed());

        const QString err = QString::fromLocal8Bit(process.readAllStandardError()).trimmed();

        if (process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0) {
            if (details) *details = err;
            return true;
        }
        errors << command.first + ": " + (err.isEmpty() ? QStringLiteral("no output") : err);
    }

    if (details) *details = errors.join(" | ");
    return false;
}

static bool runRecommendationScript(const fs::path &scriptPath, int mood,
                                    const QString &runId, bool curated,
                                    bool ignorePlayed, bool ignoreLiked,
                                    const QStringList &platforms, int reserve,
                                    bool hideAiSlop, const QString &aiSlopMarks,
                                    const QString &aiSlopAllowed,
                                    QString *details) {
    const QString script = pathToQString(scriptPath);
    const QString moodArg = QString::number(mood);

    // runId is echoed back in recommendations_meta.json so we can tell a fresh
    // result from a leftover file.
    QStringList scriptArgs{ script, moodArg, runId };
    // Appended, not inserted: recommend.py strips the flag before reading the
    // positional arguments, so order does not matter to it -- but keeping the
    // positionals first means the command line still reads the way every
    // previous build logged it.
    if (curated)
        scriptArgs << "--curated";
    if (ignorePlayed)
        scriptArgs << "--ignore-played";
    if (ignoreLiked)
        scriptArgs << "--ignore-liked";
    // The AI slop filter, and the user's hand marks as one JSON argument --
    // the same encoding --platforms= uses. Marks only count while it is on.
    if (hideAiSlop) {
        scriptArgs << "--hide-ai-slop";
        if (!aiSlopMarks.isEmpty())
            scriptArgs << QStringLiteral("--ai-slop-marks=") + aiSlopMarks;
        if (!aiSlopAllowed.isEmpty())
            scriptArgs << QStringLiteral("--ai-slop-allowed=") + aiSlopAllowed;
    }
    // The platform picker, as one JSON argument: the ids are plain today, but
    // IGDB's names carry '|' and '/', and JSON is the one encoding recommend.py
    // already parses without a second escaping scheme. Nothing ticked passes
    // nothing at all, so the PC-only command line is unchanged.
    if (!platforms.isEmpty()) {
        QStringList sorted = platforms;
        sorted.sort();
        scriptArgs << QStringLiteral("--platforms=")
                          + QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(sorted))
                                                  .toJson(QJsonDocument::Compact));
        if (reserve > 0)
            scriptArgs << QStringLiteral("--reserve=%1").arg(reserve);
    }

    const QList<QPair<QString, QStringList>> commands = pythonCommands(scriptArgs);

    QStringList errors;
    for (const auto &command : commands) {
        QProcess process;
        process.setWorkingDirectory(pathToQString(scriptPath.parent_path()));
        process.start(command.first, command.second);

        if (!process.waitForStarted(5000)) {
            errors << command.first + ": " + process.errorString();
            continue;
        }

        if (!process.waitForFinished(120000)) {
            process.kill();
            process.waitForFinished(3000);
            errors << command.first + ": timed out";
            continue;
        }

        if (process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0) {
            // Success still carries diagnostics worth keeping. recommend.py
            // exits 0 and warns on stderr when it ran but had nothing to work
            // with -- no genre data, a stale catalog -- and that warning is the
            // explanation for an empty list. Clearing details here threw away
            // the answer to "it worked, so why is there nothing on screen".
            if (details)
                *details = QString::fromLocal8Bit(process.readAllStandardError()).trimmed();
            return true;
        }

        QString err = QString::fromLocal8Bit(process.readAllStandardError()).trimmed();
        QString out = QString::fromLocal8Bit(process.readAllStandardOutput()).trimmed();
        errors << command.first + ": " + (err.isEmpty() ? out : err);
    }

    if (details) *details = errors.join(" | ");
    return false;
}

// Fire-and-forget maintenance script (sync / retrain). Runs with the analytics
// folder as the working directory so the scripts resolve their own data files
// the same way regardless of where the launcher was started from.
// Returns false if the script could not be run to a clean exit.
//
// This used to return void and discard everything. When the post-play sync
// failed â€” Postgres down, a missing dependency, a constraint error â€” the new
// session never reached the database, yet the recommendation run that followed
// still succeeded against the *stale* data and the UI reported
// "ML recommendations ready". The user saw a refresh that provably could not
// change anything, with nothing to indicate why.
static bool runPythonScript(const fs::path &scriptPath, QString *details = nullptr,
                            QString *stdOut = nullptr,
                            const QStringList &extraArgs = QStringList(),
                            int timeoutMs = 300000) {
    std::error_code ec;
    if (!fs::exists(scriptPath, ec) || ec) {
        if (details) *details = "script not found: " + pathToQString(scriptPath);
        return false;
    }

    const QString script = pathToQString(scriptPath);
    const QString workingDir = pathToQString(scriptPath.parent_path());

    QStringList errors;
    for (const auto &command : pythonCommands(QStringList{ script } + extraArgs)) {
        QProcess process;
        process.setWorkingDirectory(workingDir);
        process.start(command.first, command.second);

        if (!process.waitForStarted(5000)) {
            errors << command.first + ": " + process.errorString();
            continue;
        }

        if (!process.waitForFinished(timeoutMs)) {
            process.kill();
            process.waitForFinished(3000);
            errors << command.first + ": timed out";
            continue;
        }

        const QString out = QString::fromLocal8Bit(process.readAllStandardOutput()).trimmed();

        if (process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0) {
            if (stdOut) *stdOut = out;
            return true;
        }

        const QString err = QString::fromLocal8Bit(process.readAllStandardError()).trimmed();
        errors << command.first + ": " + (err.isEmpty() ? out : err);
    }

    if (details) *details = errors.join(" | ");
    return false;
}

static QVariantMap findGameByName(const QVariantList &games, const QString &name) {
    for (const QVariant &entry : games) {
        const QVariantMap game = entry.toMap();
        if (QString::compare(game.value("name").toString(), name, Qt::CaseInsensitive) == 0)
            return game;
    }

    // Fall back to the canonical form. Exact comparison alone missed titles
    // that differ only in punctuation between the launcher and the database â€”
    // "Stick Fight The Game" (the folder) versus "Stick Fight: The Game" (the
    // resolved name) â€” and those rendered as "NOT IN LIBRARY" despite being
    // installed. Same rule as make_canonical() in game_manager.cpp.
    const std::string wanted = make_canonical(name.toStdString());
    if (wanted.empty())
        return {};

    for (const QVariant &entry : games) {
        const QVariantMap game = entry.toMap();
        if (make_canonical(game.value("name").toString().toStdString()) == wanted)
            return game;
    }
    return {};
}

// The IGDB half of a game row: developer, rating, time to beat, genres. Shared
// so a game that is no longer installed describes itself exactly as it did when
// it was -- the played ledger used to hardcode "Unknown" in all five slots and a
// game hearted out of the Played tab looked like it had lost its metadata.
//
// Every slot is written on both paths, so calling this on a row that already
// carries stale placeholders replaces them.
void applyGameMetadata(QVariantMap &game, long long igdbId) {
    if (igdbId <= 0) {
        game["developer"]  = QString("Unknown");
        game["rating"]     = 0.0;
        game["timeToBeat"] = QString("N/A");
        game["genres"]     = QString("Unknown");
        game["tags"]       = QString("Unknown");
        game["timeToBeatSeconds"] = 0;
        game["releaseYear"]       = 0;
        game["gameModes"]         = QStringList();
        return;
    }

    const GameMetadata meta = get_game_metadata(igdbId);
    game["developer"]  = QString::fromStdString(meta.developer);
    game["rating"]     = meta.rating;
    game["timeToBeat"] = (meta.time_to_beat_seconds > 0)
                         ? QString::number(meta.time_to_beat_seconds / 3600) + " Hours"
                         : "N/A";

    const auto join = [](const std::vector<std::string> &values) {
        QStringList parts;
        for (const std::string &value : values)
            parts << QString::fromStdString(value);
        return parts.join(", ");
    };

    const QString genres = join(meta.main_genres);
    const QString tags   = join(meta.all_genres);
    game["genres"] = genres.isEmpty() ? QString("Unknown") : genres;
    game["tags"]   = tags.isEmpty()   ? QString("Unknown") : tags;

    // For the filter panel: figures rather than the labels above.
    QStringList modes;
    for (const std::string &mode : meta.game_modes)
        modes << QString::fromStdString(mode);
    game["timeToBeatSeconds"] = static_cast<qlonglong>(meta.time_to_beat_seconds);
    game["releaseYear"]       = meta.release_year;
    game["gameModes"]         = modes;
}

// Whether a row still has nothing but the placeholders applyGameMetadata()
// writes for an unresolved game. Developer and genres together, because a
// handful of real games genuinely have one or the other missing upstream.
static bool metadataIsBlank(const QVariantMap &item) {
    const QString developer = item.value("developer").toString();
    const QString genres    = item.value("genres").toString();
    return (developer.isEmpty() || developer == "Unknown") &&
           (genres.isEmpty()    || genres    == "Unknown");
}

// Stands up the keys a details page reads straight off the row, for a game no
// list could supply one for. QML renders a missing key as "undefined", so they
// all have to exist even where the answer is not known yet -- applyGameMetadata()
// writes its own placeholders for an id of 0, and ensureMetadata() replaces
// those with the real values when the page opens.
static QVariantMap bareSnapshotFor(const QString &name) {
    QVariantMap snapshot;
    snapshot["name"]       = name;
    snapshot["source"]     = "IGDB";
    snapshot["matched"]    = false;
    snapshot["installDir"] = QString();
    snapshot["steamAppId"] = 0;
    snapshot["playtime"]   = "Not in library";
    snapshot["lastPlayed"] = "N/A";
    applyGameMetadata(snapshot, igdb_cached_id_for(name.toStdString()));
    return snapshot;
}

// tray_watchlist.txt -- the library as both watchers read it, LibraryWatch
// while the launcher is open and VortexTray.exe while it is closed:
// KEY \t NAME \t SOURCE \t APPID \t INSTALL_DIR \t GAME_PATH. The key is the
// one this launcher records sessions under, so their sessions land on the same
// row. A game removed from the library is not in m_internalGames and so is not
// watched.
static void writeTrayWatchlist(const fs::path &baseDir,
                               const std::vector<BridgeGame> &games) {
    // Same rule as installed_games.txt: an empty or interrupted scan must not
    // leave the watchers watching nothing.
    if (games.empty()) return;

    const auto clean = [](std::string s) {
        std::replace(s.begin(), s.end(), '\t', ' ');
        std::replace(s.begin(), s.end(), '\n', ' ');
        return s;
    };
    std::ostringstream out;
    out << "# Library for Vortex's playtime watchers. Written by the launcher.\n";
    out << "# Format: KEY\tNAME\tSOURCE\tAPPID\tINSTALL_DIR\tGAME_PATH\n";
    for (const BridgeGame &game : games) {
        if (game.installDir.empty()) continue;
        const std::string source = game.source == "Steam" ? "Steam"
                                   : game.source == "Epic" ? "Epic"
                                   : game.source == "Switch" ? "Switch"
                                   : game.source == "3DS"    ? "3DS"
                                   : game.source == "DS"     ? "DS"
                                   : game.source == "PS2"    ? "PS2"
                                   : game.source == "PS1"    ? "PS1"
                                   : game.source == "N64"    ? "N64"
                                   : game.source == "NES"    ? "NES"
                                   : game.source == "SNES"   ? "SNES"
                                   : game.source == "Atari 2600" ? "Atari 2600"
                                   : game.source == "Atari 5200" ? "Atari 5200"
                                   : game.source == "Atari 7800" ? "Atari 7800"
                                   : game.source == "Atari Jaguar" ? "Atari Jaguar"
                                   : game.source == "Genesis" ? "Genesis"
                                   : game.source == "Sega 32X" ? "Sega 32X"
                                   : game.source == "Sega CD" ? "Sega CD"
                                   : game.source == "Saturn" ? "Saturn"
                                   : game.source == "Dreamcast" ? "Dreamcast"
                                   : game.source == "CD-i" ? "CD-i"
                                   : game.source == "Game Boy" ? "Game Boy"
                                   : game.source == "GBA"    ? "GBA"
                                   : game.source == "GameCube" ? "GameCube"
                                   : game.source == "Wii"    ? "Wii"
                                   : game.source == "Wii U"  ? "Wii U"
                                   : game.source == "Xbox"   ? "Xbox"
                                   : game.source == "Xbox 360" ? "Xbox 360"
                                   : game.source == "PS3"    ? "PS3"
                                   : game.source == "PS4"    ? "PS4"
                                   : game.source == "PSP"    ? "PSP"
                                   : game.source == "PS Vita" ? "PS Vita"
                                   : game.isRiot         ? "Riot"
                                   : game.isEa            ? "EA"
                                                          : "Local";
        out << clean(makePtKey(game)) << '\t' << clean(game.name) << '\t' << source
            << '\t' << game.appid << '\t' << clean(game.installDir.u8string()) << '\t'
            << clean(game.gamePath.u8string()) << '\n';
    }

    // LibraryWatch reloads when the file's time moves, so leave it be when
    // nothing in it changed.
    const fs::path path = baseDir / "tray_watchlist.txt";
    {
        std::ifstream current(path);
        std::ostringstream text;
        if (current && (text << current.rdbuf()) && text.str() == out.str())
            return;
    }
    if (!write_file_durably(path, out.str()))
        vlog::line("Watch", "could not save the library for the playtime watchers");
}

void VortexBridge::updateWatchlist() {
    // Mid-scan or mid-rename the keys are provisional; both write it as they end.
    if (!m_libraryResolved || m_isLoading || m_renamesInFlight > 0) return;
    writeTrayWatchlist(m_baseDir, m_internalGames);
}

// The set of games that exist on this machine right now, with the exact names
// the UI shows. The analytics side cannot work either of those out for itself:
// igdb_cache.txt is append-only and is never pruned on uninstall, and it is
// keyed by the folder or Steam name that was searched rather than the resolved
// name the launcher displays.
static void writeInstalledGames(const fs::path &baseDir,
                                const std::vector<BridgeGame> &games) {
    // Never blank the file from an empty scan â€” a failed or interrupted scan
    // would otherwise wipe the library section on the next sync.
    if (games.empty()) return;

    std::ofstream out(baseDir / "installed_games.txt");
    if (!out) return;

    out << "# Games installed as of the last successful scan.\n";
    out << "# Written by the launcher; read by analytics/sync_local_data.py.\n";
    out << "# Format: NAME|SOURCE|IGDB_ID|PLAYTIME_SECONDS|LAST_PLAYED|INSTALL_DIR\n";
    for (const BridgeGame &game : games) {
        // Steam's own totals, carried across so the recommender can use
        // them.
        //
        // Vortex only records play it was running to see, so someone who
        // played through Steam before it had a completely empty taste profile no
        // matter how many hours they had. Steam counts every session and
        // knows when the last one was; both are needed, because interest
        // decays with recency and a lifetime total cannot be weighted on
        // its own.
        //
        // Only play the session log does NOT have is exported, for every
        // game: synthesize_steam_sessions() turns this figure into synthetic
        // sessions beside the logged ones, so anything already in
        // playtime_sessions.log would be counted twice. While Vortex owns the
        // total that is the baseline -- Steam's import, a launcher's unlogged
        // remainder, or hours entered by hand. In "use Steam's own playtime"
        // mode it is Steam's live figure less what Vortex logged, since
        // Steam counts Vortex's sessions too.
        //
        // Recency needs a date to decay from: Steam's last-played, else the
        // last session Vortex saw, else when the hours were entered. With
        // none of them the history is left out rather than placed at "now".
        const std::string ptKey = makePtKey(game);
        const PlayStat stat = get_play_stat(ptKey);
        const bool steam = game.source == "Steam" && game.appid > 0;
        long long playtimeSeconds = stat.baseline_seconds;
        if (steam && use_steam_playtime()) {
            const long long logged = stat.seconds - stat.baseline_seconds;
            playtimeSeconds = std::max(0LL, get_steam_playtime_seconds(game.appid) - logged);
        }
        long long lastPlayed = 0;
        if (playtimeSeconds > 0) {
            if (steam)
                lastPlayed = get_steam_last_played(game.appid);
            if (lastPlayed <= 0)
                for (const auto &session : recorded_sessions(ptKey))
                    lastPlayed = std::max<long long>(lastPlayed, session.second);
            if (lastPlayed <= 0)
                lastPlayed = manual_edit_time(ptKey);
        }

        // INSTALL_DIR goes last, after every column the analytics side reads
        // by position. It is what the next scan uses to tell that a game now
        // resolves to a different IGDB id -- see readPreviousIgdbIds().
        out << game.name << "|" << game.source << "|" << game.igdb_id
            << "|" << playtimeSeconds << "|" << lastPlayed
            << "|" << game.installDir.string() << "\n";
    }
}

// Each install directory's IGDB id as of the last scan, keyed like the name
// overrides. The directory is the one thing that stays put when the id
// changes; the name usually changes with it. Read from the end of the line,
// because a path never holds a pipe but a title might. Files written before
// INSTALL_DIR existed yield nothing, so the first scan after an upgrade simply
// detects no changes.
static QHash<QString, long long> readPreviousIgdbIds(const fs::path &baseDir) {
    QHash<QString, long long> ids;
    std::ifstream file(baseDir / "installed_games.txt");
    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;

        std::vector<std::string> fields;
        for (size_t start = 0;;) {
            const size_t pipe = line.find('|', start);
            fields.push_back(line.substr(start, pipe == std::string::npos
                                                    ? std::string::npos
                                                    : pipe - start));
            if (pipe == std::string::npos) break;
            start = pipe + 1;
        }
        // NAME|SOURCE|IGDB_ID|PLAYTIME_SECONDS|LAST_PLAYED|INSTALL_DIR
        if (fields.size() < 6 || fields.back().empty()) continue;

        const std::string &id = fields[fields.size() - 4];
        if (id.empty() || id.size() > 18
            || id.find_first_not_of("0123456789") != std::string::npos)
            continue;
        ids.insert(overrideKey(fs::path(fields.back())), std::stoll(id));
    }
    return ids;
}

static QVariantMap recommendationFromGameMap(QVariantMap game, double score, bool matched) {
    game["score"] = score;
    game["matched"] = matched;
    if (!game.contains("source"))
        game["source"] = matched ? "Library" : "ML";
    return game;
}

// Confirms recommendations.json was produced by the run we just started.
// Without this the bridge happily displayed a stale file as a fresh result
// whenever the script failed. A nonce beats a timestamp here because the build
// copies analytics/ next to the exe on every build, rewriting mtimes.
// catalogAgeDays, when given, receives the sidecar's catalog_age_days for a
// matching run, or -1 when the run did not match or the catalog is empty.
// catalogNonPcRows likewise receives catalog_non_pc_rows, or -1, and
// platformCounts the platform picker's per-checkbox game counts.
static bool recommendationRunMatches(const fs::path &metaPath, const QString &runId,
                                     double *catalogAgeDays = nullptr,
                                     int *catalogNonPcRows = nullptr,
                                     QVariantMap *platformCounts = nullptr) {
    if (catalogAgeDays) *catalogAgeDays = -1.0;
    if (catalogNonPcRows) *catalogNonPcRows = -1;
    if (platformCounts) platformCounts->clear();

    QFile file(pathToQString(metaPath));
    if (!file.open(QIODevice::ReadOnly))
        return false;

    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject())
        return false;

    const QJsonObject meta = doc.object();
    if (meta.value("run_id").toString() != runId)
        return false;

    if (catalogAgeDays) {
        const QJsonValue age = meta.value("catalog_age_days");
        if (age.isDouble())
            *catalogAgeDays = age.toDouble();
    }
    if (catalogNonPcRows) {
        const QJsonValue rows = meta.value("catalog_non_pc_rows");
        if (rows.isDouble())
            *catalogNonPcRows = rows.toInt(-1);
    }
    if (platformCounts)
        *platformCounts = meta.value("platform_counts").toObject().toVariantMap();
    return true;
}

static QVariantList readRecommendationJson(const fs::path &jsonPath, const QVariantList &games) {
    QFile file(pathToQString(jsonPath));
    if (!file.open(QIODevice::ReadOnly))
        return {};

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    // Must stay a top-level array. Anything else silently degrades to the
    // local fallback, so per-item metadata goes in the items themselves and
    // run metadata goes in the sidecar file.
    if (parseError.error != QJsonParseError::NoError || !doc.isArray())
        return {};

    QVariantList list;
    for (const QJsonValue &value : doc.array()) {
        if (!value.isObject()) continue;

        const QJsonObject object = value.toObject();
        const QString name = object.value("name").toString().trimmed();
        if (name.isEmpty()) continue;

        const double score = object.value("score").toDouble(0.0);
        const QString reason = object.value("reason").toString();
        const QString section = object.value("section").toString("library");

        // The evidence behind `reason`: the user's own games this pick
        // resembles, most similar first. recommend.py fills it from
        // scoring.inspiration_sources(); absent from an older
        // recommendations.json, which is why nothing here requires it.
        QVariantList inspiredBy;
        for (const QJsonValue &entry : object.value("inspiredBy").toArray()) {
            const QJsonObject src = entry.toObject();
            QVariantMap one;
            one["name"]       = src.value("name").toString();
            one["similarity"] = src.value("similarity").toDouble(0.0);
            one["played"]     = src.value("played").toBool(false);
            inspiredBy << one;
        }

        QVariantMap matchedGame = findGameByName(games, name);
        if (!matchedGame.isEmpty()) {
            // A game that IS in the library has no business under a heading
            // that reads "Not in your library yet". The recommender decides
            // the section from the `installed` flag, so this only fires when
            // that flag is wrong -- which is how a locally installed game
            // ended up presented as a discovery. Fixed at the source in
            // sync_local_data.py; kept here so a future mismatch is caught
            // and named rather than drawn on screen.
            // Both unowned sections: Discover and the platform picker's row.
            if (section != "library") {
                vlog::item("Recommend", name.toStdString(), vlog::Status::Skipped,
                           "listed as discovery but it is in the library");
                continue;
            }

            QVariantMap item = recommendationFromGameMap(matchedGame, score, true);
            // recommendationFromGameMap starts from the library map, so these
            // have to be set after it or the keys are simply absent.
            item["reason"] = reason;
            item["section"] = section;
            item["inspiredBy"] = inspiredBy;
            list << item;
            continue;
        }

        // The mirror of the guard above: a "from your library" pick that
        // matches nothing in the library is not a library pick. It used to be
        // drawn as a grey "NOT IN LIBRARY" placeholder sitting in the library
        // grid -- games the user had since uninstalled or deleted, kept alive
        // by a stale `installed` flag in the analytics database. Nothing here
        // can rescue such an entry: there is no cover, no playtime and no
        // install path to show, and the section it claims promises all three.
        if (section == "library") {
            vlog::item("Recommend", name.toStdString(), vlog::Status::Skipped,
                       "listed as library but it is not installed");
            continue;
        }

        // Unowned discovery candidate: everything the details page needs
        // travels with the item, because there is no library entry to read.
        QVariantMap item;
        item["name"] = name;
        item["score"] = score;
        item["reason"] = reason;
        item["section"] = section;
        item["inspiredBy"] = inspiredBy;
        item["source"] = "IGDB";
        item["developer"] = object.value("developer").toString("Unknown");
        item["rating"] = object.value("rating").toDouble(0.0);
        item["genres"] = object.value("genres").toString("Unknown");
        item["tags"] = object.value("tags").toString("Unknown");
        item["timeToBeat"] = object.value("timeToBeat").toString("N/A");
        item["steamAppId"] = object.value("steamAppId").toInt(0);
        item["coverUrl"] = object.value("coverUrl").toString();
        item["releasedAt"] = object.value("releasedAt").toString();
        // Empty for PC games; "PlayStation 5 Â· Nintendo Switch" for a pick the
        // "Include all platforms" setting let in. The card shows it as a pill.
        item["platforms"] = object.value("platforms").toString();
        // "Steam Â· Very Positive (950)" for a game admitted on Steam reviews
        // alone (IGDB has too few ratings for it); absent, so empty, otherwise.
        item["steamLabel"] = object.value("steamLabel").toString();
        item["playtime"] = "Not in library";
        item["lastPlayed"] = "N/A";
        // Nothing is installed for these, but the key has to exist: the details
        // page reads it directly and QML cannot assign undefined to a QString.
        item["installDir"] = QString();
        item["status"] = 0.0;
        item["matched"] = false;

        // Art loads live by URL; nothing is downloaded for these. IGDB's cover
        // goes in only for prepareLiveArtwork() to judge: it stays only once
        // SteamGridDB has answered with no grid, and is cleared until then
        // (applyLiveArtFallback()). The hero likewise -- GameDetails blurs a
        // portrait stand-in deliberately rather than stretching it sharp.
        const QString coverUrl = item.value("coverUrl").toString();
        const QString heroUrl = igdbHeroUrl(coverUrl);
        item["coverPath"] = coverUrl;
        item["heroPath"] = heroUrl.isEmpty() ? coverUrl : heroUrl;
        item["logoPath"] = QString();
        list << item;
    }

    return list;
}

static QVariantList buildLocalRecommendationFallback(const QVariantList &games) {
    std::vector<std::pair<double, QVariantMap>> ranked;

    for (const QVariant &entry : games) {
        QVariantMap game = entry.toMap();
        const double status = game.value("status").toDouble();

        double rating = game.value("rating").toDouble();
        if (rating > 10.0) rating /= 100.0;
        else rating /= 10.0;

        // Weights mirror the Python ranker's [0,1] range so the score badge in
        // the UI means the same thing whichever ranker produced it. This
        // fallback has no vectorizer, so it cannot honour mood or similarity â€”
        // the status line says so rather than passing itself off as ML output.
        double score = rating * 0.75;
        if (status > 0.0) score += 0.20;
        if (game.value("source").toString() == "Steam") score += 0.05;
        if (score > 1.0) score = 1.0;

        ranked.push_back({ score, recommendationFromGameMap(game, score, true) });
    }

    std::sort(ranked.begin(), ranked.end(),
              [](const auto &a, const auto &b) { return a.first > b.first; });

    QVariantList list;
    const size_t count = std::min<size_t>(10, ranked.size());
    for (size_t i = 0; i < count; ++i)
        list << ranked[i].second;

    return list;
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// Build one QVariantMap from a BridgeGame (called from background thread â€“ safe
// because QVariant types are reentrant value types).
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
QVariantMap VortexBridge::buildGameMap(const BridgeGame &bg) const {
    fs::path imageRoot  = m_baseDir / "Images";
    fs::path gameDir    = imageRoot / steamgriddb_image_folder_name(bg.name);
    std::string ptKey   = makePtKey(bg);

    QVariantMap game;
    game["name"]       = QString::fromStdString(bg.name);
    game["source"]     = QString::fromStdString(bg.source);
    game["isEa"]       = bg.isEa;
    game["isRiot"]     = bg.isRiot;
    game["isEpic"]     = bg.source == "Epic";
    game["isSwitch"]   = bg.source == "Switch";
    game["switchTitleId"] = QString::fromStdString(bg.switchTitleId);
    game["isN3ds"]     = bg.source == "3DS";
    game["n3dsTitleId"] = QString::fromStdString(bg.n3dsTitleId);
    game["isDs"]       = bg.source == "DS";
    game["dsGameCode"] = QString::fromStdString(bg.dsGameCode);
    game["isPs2"]      = bg.source == "PS2";
    game["ps2Serial"]  = QString::fromStdString(bg.ps2Serial);
    game["isPs1"]      = bg.source == "PS1";
    game["ps1Serial"]  = QString::fromStdString(bg.ps1Serial);
    game["isN64"]      = bg.source == "N64";
    game["n64GameCode"] = QString::fromStdString(bg.n64GameCode);
    game["isNes"]      = bg.source == "NES";
    game["nesGameCode"] = QString::fromStdString(bg.nesGameCode);
    game["isSnes"]     = bg.source == "SNES";
    game["isA2600"]    = bg.source == "Atari 2600";
    game["isA5200"]    = bg.source == "Atari 5200";
    game["isA7800"]    = bg.source == "Atari 7800";
    game["isJaguar"]    = bg.source == "Atari Jaguar";
    game["isGenesis"]  = bg.source == "Genesis";
    game["isSega32x"]  = bg.source == "Sega 32X";
    game["isSegaCd"]   = bg.source == "Sega CD";
    game["isSaturn"]   = bg.source == "Saturn";
    game["isDreamcast"]   = bg.source == "Dreamcast";
    game["isCdi"]   = bg.source == "CD-i";
    game["isGameBoy"]  = bg.source == "Game Boy";
    game["isGba"]      = bg.source == "GBA";
    game["gbModel"]    = QString::fromStdString(bg.gbModel);
    game["isGameCube"] = bg.source == "GameCube";
    game["gcGameId"]   = QString::fromStdString(bg.gcGameId);
    game["isWii"]      = bg.source == "Wii";
    game["wiiGameId"]  = QString::fromStdString(bg.wiiGameId);
    game["isWiiU"]     = bg.source == "Wii U";
    game["wiiuTitleId"] = QString::fromStdString(bg.wiiuTitleId);
    game["isXbox"]     = bg.source == "Xbox";
    game["xboxTitleId"] = QString::fromStdString(bg.xboxTitleId);
    game["xboxTitleCode"] = QString::fromStdString(xbox_title_code(bg.xboxTitleId));
    game["isXbox360"]  = bg.source == "Xbox 360";
    game["x360TitleId"] = QString::fromStdString(bg.x360TitleId);
    game["isPs3"]      = bg.source == "PS3";
    game["ps3Serial"]  = QString::fromStdString(bg.ps3Serial);
    game["isPs4"]      = bg.source == "PS4";
    game["ps4TitleId"] = QString::fromStdString(bg.ps4TitleId);
    game["isPsp"]      = bg.source == "PSP";
    game["pspSerial"]  = QString::fromStdString(bg.pspSerial);
    game["isVita"]     = bg.source == "PS Vita";
    game["vitaTitleId"] = QString::fromStdString(bg.vitaTitleId);
    game["epicAppName"]   = QString::fromStdString(bg.epicAppName);
    game["epicNamespace"] = QString::fromStdString(bg.epicNamespace);
    game["epicItemId"]    = QString::fromStdString(bg.epicItemId);
    game["epicViaLegendary"] = bg.epicViaLegendary;
    game["appid"]      = bg.appid;
    // The key every details page and the Steam lookups read; the other row
    // kinds (played, owned, recommended) already carry it.
    game["steamAppId"] = bg.source == "Steam" ? bg.appid : 0;
    game["familyShared"] = bg.sharedBy != 0;
    game["sharedById"]   = bg.sharedBy != 0 ? QString::number(bg.sharedBy) : QString();
    game["installDir"] = QString::fromStdString(bg.installDir.string());
    game["gamePath"]   = QString::fromStdString(bg.gamePath.string());   // empty for Steam

    game["coverPath"]  = findImagePath(gameDir, "grid");
    game["heroPath"]   = findImagePath(gameDir, "hero");
    game["logoPath"]   = findImagePath(gameDir, "logo");
    // No hero anywhere: the cover stands in, which FrostedHero recognises as
    // portrait and blurs into a tinted backdrop. Without it a game that has a
    // logo got bare fill behind it, since the centred cover only shows when
    // there is no logo.
    if (game["heroPath"].toString().isEmpty())
        game["heroPath"] = game["coverPath"];

    // One read of the stats file, not one per figure -- this runs for every row
    // on every list rebuild, and twice per game during a scan.
    const PlayStat stat = get_play_stat(ptKey);

    // Vortex's own record is the total: Steam's lifetime figure imported once
    // when the game was first seen, plus every session since. The exception is
    // the "use Steam's own playtime" setting, which hands Steam titles back to
    // Steam's live figure for anyone who plays outside the launcher.

    long long ptSec        = 0;
    bool      steamSourced = false;
    if (use_steam_playtime() && bg.source == "Steam") {
        ptSec        = get_steam_playtime_seconds(bg.appid);
        steamSourced = ptSec > 0;
    }
    if (ptSec <= 0)
        ptSec = stat.seconds;

    const long long idleSec = std::min(stat.idle_seconds, ptSec);

    // Steam's figure is displayed exactly as Steam reports it. It covers
    // sessions Vortex never watched, so taking out idle that was only ever
    // measured for our own would produce a number meaning neither one thing nor
    // the other. The flag is on steamSourced rather than the setting because
    // the fallback above lands on our own total, which idle does apply to.
    const long long activeSec = steamSourced ? ptSec : ptSec - idleSec;

    game["playtime"]     = formatPlaytimeLabel(activeSec);
    game["idleTime"]     = formatPlaytimeLabel(idleSec);
    game["idleSeconds"]  = static_cast<qlonglong>(idleSec);
    game["idleDeducted"] = !steamSourced;
    game["totalPlaytime"] = formatPlaytimeLabel(ptSec);
    game["lastPlayed"] = getLastPlayedDate(ptKey, m_baseDir);

    // The same three facts in a form something other than a label can use: the
    // Played tab keys its ledger on playKey, sorts on lastPlayedAt and sums
    // playtimeSeconds. Derived here rather than recomputed there, so the tab and
    // the details page can never disagree about how long you played something.
    game["playKey"]         = QString::fromStdString(ptKey);
    game["playtimeSeconds"] = static_cast<qlonglong>(activeSec);

    // Steam knows the exact second; everything else is pinned to the day its
    // last session ended.
    long long lastPlayedAt = 0;
    if (bg.source == "Steam")
        lastPlayedAt = get_steam_last_played(bg.appid);
    if (lastPlayedAt <= 0)
        lastPlayedAt = parseDateToEpoch(game["lastPlayed"].toString());
    game["lastPlayedAt"] = static_cast<qlonglong>(lastPlayedAt);

    applyGameMetadata(game, bg.igdb_id);
    addLibraryFacts(game, bg);

    game["status"] = get_game_preference(bg.name);
    return game;
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// Lightweight refresh â€” rebuilds QVariantList from cached m_internalGames.
// Does NOT re-scan or hit the network. Called after preference / playtime changes.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
void VortexBridge::refreshGameList() {
    QVariantList list;
    list.reserve(static_cast<int>(m_internalGames.size()));
    for (const BridgeGame &bg : m_internalGames)
        list << buildGameMap(bg);
    m_gameList = list;
    invalidateGameIndex();
    syncPlayedLedger();
    updateWatchRunning();
    emit gameListChanged();
    emit favoritesChanged();
}

// Public entry point. Coalesces bursts of calls: hearting a game, finishing a
// game and switching tabs can all fire in quick succession, and each one used
// to spawn its own Python interpreter (~1-3s of startup) for a result that the
// next call immediately discarded.
void VortexBridge::loadRecommendations() {
    if (m_isRecommendationLoading) {
        m_recommendationQueued = true;
        return;
    }

    if (!m_debounce) {
        m_debounce = new QTimer(this);
        m_debounce->setSingleShot(true);
        m_debounce->setInterval(1200);
        connect(m_debounce, &QTimer::timeout, this, &VortexBridge::startRecommendationRun);
    }
    // Do NOT restart a window that is already running. start() would reset it
    // on every call, so holding down refresh pushed the run further away each
    // time instead of coalescing into one.
    if (!m_debounce->isActive())
        m_debounce->start();
}

void VortexBridge::startRecommendationRun() {
    if (m_isRecommendationLoading) {
        m_recommendationQueued = true;
        return;
    }
    setRecommendationLoading(true);
    if (!m_initialLoadStatusShown) {
        m_initialLoadStatusShown = true;
        setRecommendationStatus("Loading recommendations...");
    }

    const fs::path baseDir = m_baseDir;
    const int mood = m_currentMood;
    const bool curated = m_curatedOnly;
    const bool ignorePlayed = m_ignorePlayedGames;
    const bool ignoreLiked = m_ignoreLikedGames;
    const QStringList platforms = m_enabledPlatforms;
    const int reserve = m_reserveDiscoverSlots ? m_reservedDiscoverSlotCount : 0;
    const bool hideAiSlop = m_aiSlopFilter;
    const QString aiSlopMarks = aiSlopMarksJson();
    const QString aiSlopAllowed = aiSlopAllowedJson();
    const QVariantList gameListSnapshot = m_gameList;
    // Nonce proving the JSON we read came from the run we just started.
    const QString runId = QUuid::createUuid().toString(QUuid::WithoutBraces);

    QThread *thread = QThread::create([this, baseDir, mood, curated, ignorePlayed,
                                       ignoreLiked, platforms, reserve, hideAiSlop,
                                       aiSlopMarks, aiSlopAllowed, gameListSnapshot,
                                       runId]() {
        const std::optional<fs::path> scriptPath =
            existingPath(analyticsDir(baseDir) / "recommend.py");

        bool scriptAttempted = false;
        bool scriptOk = false;
        QString scriptDetails;

        vlog::phase("Recommendations");

        if (scriptPath) {
            scriptAttempted = true;
            scriptOk = runRecommendationScript(*scriptPath, mood, runId, curated,
                                               ignorePlayed, ignoreLiked,
                                               platforms, reserve, hideAiSlop,
                                               aiSlopMarks, aiSlopAllowed,
                                               &scriptDetails);

            // scriptDetails used to be captured here and then never read, so
            // the one thing that could explain a failure -- the Python stderr,
            // which says exactly what went wrong -- was thrown away, and the
            // user was left with "ML unavailable" and no way to find out why.
            if (scriptOk) {
                vlog::item("Recommend", "recommend.py", vlog::Status::Ok,
                           "mood " + std::to_string(mood) +
                           (curated ? ", curated" : "") +
                           (ignorePlayed ? ", ignoring played" : "") +
                           (ignoreLiked ? ", ignoring liked" : "") +
                           (hideAiSlop ? ", hiding AI slop" : "") +
                           (platforms.isEmpty()
                                ? std::string()
                                : ", platforms " + platforms.join(',').toStdString()
                                      + (reserve > 0 ? ", " + std::to_string(reserve)
                                                           + " reserved"
                                                     : std::string())));
                // Warnings from a successful run: "no genre data", "catalog is
                // N days old". These are why an empty list is empty.
                for (const QString &warning : scriptDetails.split('\n', Qt::SkipEmptyParts))
                    vlog::line("Recommend", warning.trimmed().toStdString());
            } else {
                vlog::item("Recommend", "recommend.py", vlog::Status::Fail,
                           scriptDetails.isEmpty()
                               ? "no output"
                               : scriptDetails.toStdString());
            }
        } else {
            vlog::item("Recommend", "recommend.py", vlog::Status::Skipped,
                       "not found in analytics/");
        }

        QVariantList recommendations;
        QString status;
        const std::optional<fs::path> jsonPath =
            existingPath(analyticsDir(baseDir) / "recommendations.json");
        const fs::path metaPath = analyticsDir(baseDir) / "recommendations_meta.json";

        // Only trust the file if the sidecar echoes our nonce. Previously the
        // JSON was read even when the script failed and reported as
        // "ML cache loaded", so a stale result was indistinguishable from a
        // fresh one -- and the build copies analytics/ over the output on
        // every build, so a committed stale file would be served as current.
        // Read even when the list itself comes back empty: an empty Discover
        // is exactly the case where the catalog's state matters most.
        // A no-op once the folder is gone; here because this already runs off
        // the UI thread, and an old cache can hold thousands of files.
        removeLegacyCandidateImages(baseDir);

        double catalogAgeDays = -1.0;
        int catalogNonPcRows = -1;
        QVariantMap platformCounts;
        const bool runMatched =
            jsonPath && recommendationRunMatches(metaPath, runId, &catalogAgeDays,
                                                 &catalogNonPcRows, &platformCounts);
        if (runMatched) {
            recommendations = readRecommendationJson(*jsonPath, gameListSnapshot);
            // Success says nothing in the header; only problems are worth a line.
            if (!recommendations.isEmpty())
                status = QString();
        }

        if (recommendations.isEmpty()) {
            recommendations = buildLocalRecommendationFallback(gameListSnapshot);
            if (recommendations.isEmpty()) {
                status = "No recommendations available";
            } else if (scriptAttempted) {
                status = scriptOk ? "ML returned no results; showing ranked library"
                                  : "ML unavailable; showing ranked library";
            } else {
                status = "ML scripts not found; showing ranked library";
            }
        }

        // The same sentence the UI shows, in the log, so a screenshot of one
        // and a copy of the other cannot disagree.
        vlog::line("Recommend", std::to_string(recommendations.size()) +
                                " shown -- " +
                                (status.isEmpty() ? std::string("ML recommendations ready")
                                                  : status.toStdString()));

        // How many discovery picks survived. Zero with no download running is
        // what the Discover empty state keys off, and what decides whether the
        // one-time catalog fetch is worth starting.
        int discoverCount = 0;
        for (const QVariant &entry : recommendations) {
            if (entry.toMap().value("section").toString() == "discover")
                ++discoverCount;
        }

        QMetaObject::invokeMethod(this, [this, recommendations, status, discoverCount,
                                         catalogAgeDays, catalogNonPcRows,
                                         platformCounts, runMatched]() {
            m_recommendationList = recommendations;
            // Live art the cache already knows goes on before the first paint;
            // the rest is looked up, the visible picks ahead of the saved lists.
            for (QVariant &entry : m_recommendationList) {
                QVariantMap item = entry.toMap();
                if (item.value("matched").toBool())
                    continue;
                prepareLiveArtwork(item, true);
                entry = item;
            }
            m_discoverCandidateCount = discoverCount;
            if (catalogAgeDays != m_catalogAgeDays) {
                m_catalogAgeDays = catalogAgeDays;
                emit catalogInfoChanged();
            }
            m_catalogNonPcRows = catalogNonPcRows;
            // Only from a run that actually reported them: a failed run says
            // nothing about the catalog, and must not blank the counts the
            // checkboxes are showing.
            if (runMatched && platformCounts != m_platformCounts) {
                m_platformCounts = platformCounts;
                emit platformCountsChanged();
            }
            setRecommendationLoading(false);
            setRecommendationStatus(status);

            // Nothing to discover from means the catalog was never fetched; an
            // old one is due its periodic refresh. Only with credentials present.
            maybeAutoFetchCatalog();
            emit recommendationListChanged();

            if (m_recommendationQueued) {
                m_recommendationQueued = false;
                loadRecommendations();
            }
        }, Qt::QueuedConnection);
    });

    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
}

// â”€â”€ Live art for one game, now, because its details page just opened.
//
// Every unowned row is already queued when its list loads; this moves the game
// a page is open on to the front, so its banner and logo are the next answer
// rather than wait behind a whole Discover grid. No-op for owned games, whose
// art is SteamGridDB's under Images/.
void VortexBridge::ensureArtwork(QString name) {
    name = name.trimmed();
    if (name.isEmpty())
        return;

    QVariantMap item = findGameByName(m_recommendationList, name);
    if (item.isEmpty())
        item = savedRowFor(name);
    if (item.isEmpty() || item.value("matched").toBool())
        return;

    // The row's own spelling: findGameByName() matches canonically, and the
    // live-art cache is keyed on the name every list shares.
    resolveLiveArtwork(item.value("name").toString(), true);
}


// Real developer, genres and rating for one unowned pick, resolved when its
// details page opens.
//
// A snapshot normally carries these from whichever list it was copied out of.
// The exception is a favourite that outlived every list -- hearted from
// Discover, un-hearted, then hearted again after the recommendations moved on
// -- which has nothing but a name to build from and rendered "Unknown" in every
// slot. igdb_cached_id_for() answers offline for any title a scan has already
// resolved; a name the cache has never seen is what the lookup below is for.
// igdb_resolve_game() writes both the resolution cache and game_metadata.txt on
// the way through, so a title costs one request per machine, hit or miss.
//
// No-op for owned games and for rows that already carry real metadata.
void VortexBridge::ensureMetadata(QString name) {
    name = name.trimmed();
    if (name.isEmpty())
        return;

    // Same list order and the same `matched` exclusion as ensureArtwork().
    QVariantMap item = findGameByName(m_recommendationList, name);
    if (item.isEmpty())
        item = findGameByName(m_wishlist, name);
    if (item.isEmpty())
        item = findGameByName(m_favoriteSnapshots, name);
    if (item.isEmpty())
        item = findGameByName(m_playedLedger, name);
    if (item.isEmpty() || item.value("matched").toBool())
        return;
    if (!metadataIsBlank(item))
        return;

    // The row's own spelling, for the same reason ensureArtwork() takes it:
    // findGameByName() matches canonically, and the caches are keyed literally.
    name = item.value("name").toString();
    if (m_metadataAsked.contains(name))
        return;      // request in flight, or IGDB has already said it has none

    const long long cached = igdb_cached_id_for(name.toStdString());
    if (cached > 0) {
        applyResolvedMetadata(name, cached);
        return;
    }

    // Blocking HTTPS, so off the UI thread -- every other network call in here
    // is dispatched the same way.
    m_metadataAsked.insert(name);
    QThread *thread = QThread::create([this, name]() {
        const long long resolved = igdb_resolve_game(name.toStdString(), false).id;
        QMetaObject::invokeMethod(this, [this, name, resolved]() {
            // Cleared only on success. A title IGDB has no answer for stays in
            // the set and is asked once per session rather than once per page
            // open; a success needs no entry, because the row stops being blank
            // and the check above returns before reaching here.
            if (resolved > 0) {
                m_metadataAsked.remove(name);
                applyResolvedMetadata(name, resolved);
            }
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
}

// Writes one resolved id's metadata into every list carrying that name, and
// emits so an open details page re-reads it. Shaped like applyLiveArtwork() and
// for the same reason: an unowned game can sit in any of these four lists at
// once, and the two that persist have to be written back to disk.
void VortexBridge::applyResolvedMetadata(const QString &name, long long igdbId) {
    auto apply = [&](QVariantList &list) {
        bool changed = false;
        for (QVariant &entry : list) {
            QVariantMap item = entry.toMap();
            if (QString::compare(item.value("name").toString(), name,
                                 Qt::CaseInsensitive) != 0)
                continue;
            if (!metadataIsBlank(item))
                continue;      // came from a live row, which knows more
            applyGameMetadata(item, igdbId);
            entry = item;
            changed = true;
        }
        return changed;
    };

    if (apply(m_recommendationList))
        emit recommendationListChanged();
    if (apply(m_wishlist)) {
        saveWishlist();
        emit wishlistChanged();
    }
    if (apply(m_favoriteSnapshots)) {
        saveFavoriteSnapshots();
        emit favoritesChanged();
    }
    if (apply(m_playedLedger)) {
        savePlayedLedger();
        emit playedGamesChanged();
    }
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// Live art for unowned games.
//
// Recommendation, wishlist, favourite and played rows for games that are not
// installed keep no image files at all. Their art slots hold remote URLs that
// QML loads directly -- SteamGridDB's CDN when it has the game (the same source
// owned games use), otherwise Steam's CDN by appid, otherwise IGDB's cover.
//
// Only the URLs are kept: in live_artwork.json, keyed by name, so a game is
// looked up once per machine however many times it reappears in Discover; and
// in the saved lists' own JSON, which they serialise whole anyway.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€

// A game SteamGridDB and Steam both had nothing for is asked again after this
// long, as the old .artwork_state negative cache did; one with art is not
// asked again unless one of its URLs dies -- an asset deleted upstream --
// which liveArtFailed() finds out from the image that would not load.
static constexpr qint64 kLiveArtEmptyRetrySeconds = 7 * 24 * 60 * 60;

static const char *const kLiveArtKeys[] = { "liveCoverUrl", "liveHeroUrl", "liveLogoUrl" };

static QString liveArtKey(const QString &name) {
    return name.trimmed().toLower();
}

// Which SteamGridDB matching an answer came from. Before 1 the search took its
// first result whatever its name, so a game SteamGridDB does not know got a
// namesake's art -- "Silver Palace" showed 1999's "Silver". Those answers, in
// live_artwork.json and in the saved rows alike, are dropped and asked again.
static constexpr int kLiveArtMatchVersion = 1;

static bool liveArtIsCurrent(const QVariantMap &art) {
    return art.value("liveArtVersion").toInt() >= kLiveArtMatchVersion;
}

// Strips a row of live art an older matching put there: the URLs, and any art
// slot still pointing at one of them, which applyLiveArtFallback() then
// refills from IGDB's cover. Art of the row's own under Images/ is untouched.
static void dropStaleLiveArt(QVariantMap &item) {
    if (liveArtIsCurrent(item) || !item.value("liveArtResolved").toBool())
        return;
    QSet<QString> stale;
    for (const char *key : kLiveArtKeys) {
        const QString url = item.value(key).toString();
        if (!url.isEmpty())
            stale.insert(url);
        item.remove(key);
    }
    for (const char *slot : { "coverPath", "heroPath", "logoPath" })
        if (stale.contains(item.value(slot).toString()))
            item.remove(slot);
    item.remove("liveArtResolved");
}

static bool liveArtHasAny(const QVariantMap &art) {
    for (const char *key : kLiveArtKeys)
        if (!art.value(key).toString().isEmpty())
            return true;
    return false;
}

// Whether a URL is a file:// path into the old CandidateImages/ cache. Rows
// written by older builds hold these, and the folder is deleted.
static bool isUnderCandidateRoot(const QString &value, const fs::path &candidateRoot) {
    if (!value.startsWith(QLatin1String("file:")))
        return false;
    const QString rootPath =
        QDir::cleanPath(QString::fromStdString(fs::absolute(candidateRoot).string()));
    const QString local = QDir::cleanPath(QUrl(value).toLocalFile());
    return local.startsWith(rootPath + QLatin1Char('/'), Qt::CaseInsensitive);
}

// Whether a slot holds a file:// path whose file is no longer there. The ledger
// keeps the path a game had while it was installed, and removeLocalGameDirectory()
// deletes the files without touching the row.
static bool isMissingLocalFile(const QString &value) {
    return value.startsWith(QLatin1String("file:"))
        && !QFileInfo::exists(QUrl(value).toLocalFile());
}

// Repoints one row's art slots. A slot holding real art under Images/ -- an
// owned or once-owned game -- is kept. One pointing into the old
// CandidateImages/ always goes, even with nothing to put in its place. An
// empty, remote or dead-file slot is rebuilt from the live URLs the row
// carries, so a better answer replaces an earlier stand-in -- but only when
// there is something to put there, so an owned game's ledger row with no
// Images/ art and no coverUrl is left as it was.
//
// IGDB's cover is the grid only once SteamGridDB has answered with none
// (`gridKnown`, `knownGrid`: VortexBridge::liveCoverAnswer()), so it is never
// shown only to be swapped for SteamGridDB's. Until then a slot holding it --
// put there by the row's builder, or saved by an earlier run -- is emptied and
// the card shows its placeholder. The hero built from IGDB's cover follows the
// same rule; with a SteamGridDB grid and no hero anywhere, the grid stands in.
static void applyLiveArtFallback(QVariantMap &item, const fs::path &candidateRoot,
                                 bool gridKnown, const QString &knownGrid) {
    const QString coverUrl = item.value("coverUrl").toString();
    const QString igdbHero = igdbHeroUrl(coverUrl);
    QString grid = item.value("liveCoverUrl").toString();
    if (grid.isEmpty())
        grid = knownGrid;   // an answer this row has not been handed yet
    const bool igdbAllowed = grid.isEmpty() && gridKnown;
    const QString cover = !grid.isEmpty() ? grid : igdbAllowed ? coverUrl : QString();
    QString hero = item.value("liveHeroUrl").toString();
    if (hero.isEmpty())
        hero = igdbAllowed && !igdbHero.isEmpty() ? igdbHero : cover;
    const QString logo = item.value("liveLogoUrl").toString();

    if (!igdbAllowed) {
        for (const char *slot : { "coverPath", "heroPath" }) {
            const QString current = item.value(slot).toString();
            if (!current.isEmpty() && (current == coverUrl || current == igdbHero))
                item[slot] = QString();
        }
    }

    auto rebuild = [&](const char *key, const QString &value) {
        const QString current = item.value(key).toString();
        if (isUnderCandidateRoot(current, candidateRoot)
            || ((current.isEmpty() || current.startsWith(QLatin1String("http"))
                 || isMissingLocalFile(current))
                && !value.isEmpty()))
            item[key] = value;
    };
    rebuild("coverPath", cover);
    rebuild("heroPath", hero);
    rebuild("logoPath", logo);
}

// Whether a row's cover is a real file of its own under Images/, and so needs
// no lookup.
static bool hasLocalCover(const QVariantMap &item, const fs::path &candidateRoot) {
    const QString cover = item.value("coverPath").toString();
    return cover.startsWith(QLatin1String("file:"))
        && !isUnderCandidateRoot(cover, candidateRoot)
        && QFileInfo::exists(QUrl(cover).toLocalFile());
}

fs::path VortexBridge::liveArtCachePath() const {
    return m_baseDir / "live_artwork.json";
}

void VortexBridge::loadLiveArtCache() {
    m_liveArtCache.clear();
    QFile file(pathToQString(liveArtCachePath()));
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    for (auto it = root.constBegin(); it != root.constEnd(); ++it) {
        if (!it.value().isObject())
            continue;
        const QVariantMap art = it.value().toObject().toVariantMap();
        if (liveArtIsCurrent(art))
            m_liveArtCache.insert(it.key(), art);
    }
}

void VortexBridge::saveLiveArtCache() const {
    QJsonObject root;
    for (auto it = m_liveArtCache.constBegin(); it != m_liveArtCache.constEnd(); ++it)
        root.insert(it.key(), QJsonObject::fromVariantMap(it.value()));
    QFile file(pathToQString(liveArtCachePath()));
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
}

// An entry with art is final. An empty one -- nothing upstream -- is retried
// once it ages out; a stamp in the future (the clock went backwards) counts
// as aged out, so a bad clock cannot hold a game's art off indefinitely.
bool VortexBridge::liveArtCacheIsFresh(const QString &name) const {
    const auto it = m_liveArtCache.constFind(liveArtKey(name));
    if (it == m_liveArtCache.constEnd())
        return false;
    if (liveArtHasAny(it.value()))
        return true;
    const qint64 at = it.value().value("at").toLongLong();
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    return at > 0 && now >= at && now - at < kLiveArtEmptyRetrySeconds;
}

// A cache entry with an age is a definitive answer, even one aged out and due
// asking again: SteamGridDB had no grid then, so IGDB's cover may show while
// it is re-asked. A dead-URL stub (no age) is not, nor is no entry at all.
VortexBridge::LiveCoverAnswer VortexBridge::liveCoverAnswer(const QString &name) const {
    LiveCoverAnswer answer;
    const QString key = liveArtKey(name);
    const auto session = m_liveCoverAnswers.constFind(key);
    if (session != m_liveCoverAnswers.constEnd()) {
        answer.known = true;
        answer.url   = session.value();
        return answer;
    }
    const auto cached = m_liveArtCache.constFind(key);
    if (cached != m_liveArtCache.constEnd() && cached.value().value("at").toLongLong() != 0) {
        answer.known = true;
        answer.url   = cached.value().value("liveCoverUrl").toString();
    }
    return answer;
}

// SteamGridDB reached, so its grid is settled whatever becomes of Steam's CDN
// probes or a Discover page's wait for an app id. A URL liveArtFailed() found
// dead counts as no grid.
void VortexBridge::noteLiveCoverAnswer(const QString &name, QString grid) {
    const QString key = liveArtKey(name);
    if (!grid.isEmpty()
        && m_liveArtCache.value(key).value("deadUrls").toStringList().contains(grid))
        grid.clear();
    m_liveCoverAnswers.insert(key, grid);

    // A page waiting on this game shows the cover now, not after a parked
    // answer's wait for IGDB's app id.
    if (browseDetailsAreFor(name)) {
        setBrowseCover(m_browseDetails, name);
        emit browseDetailsChanged();
    }
}

bool VortexBridge::browseDetailsAreFor(const QString &name) const {
    return !name.isEmpty()
        && (QString::compare(m_browseDetails.value("name").toString(), name,
                             Qt::CaseInsensitive) == 0
            || QString::compare(m_browseDetails.value("liveArtName").toString(), name,
                                Qt::CaseInsensitive) == 0);
}

void VortexBridge::setBrowseCover(QVariantMap &details, const QString &name) const {
    // An owned game's page settled its cover in applyBrowseDetails(); a lookup
    // for a namesake row must not take it away.
    if (!details.value("ownedName").toString().isEmpty())
        return;
    const LiveCoverAnswer answer = liveCoverAnswer(name);
    details["liveCoverUrl"] = answer.url;
    details["coverSettled"] = answer.known;
}

QVariantMap VortexBridge::savedRowFor(const QString &name) const {
    QVariantMap row = findGameByName(m_wishlist, name);
    if (row.isEmpty())
        row = findGameByName(m_favoriteSnapshots, name);
    if (row.isEmpty())
        row = findGameByName(m_playedLedger, name);
    return row;
}

void VortexBridge::prepareLiveArtwork(QVariantMap &row, bool urgent) {
    const QString name = row.value("name").toString();
    const fs::path legacyRoot = legacyCandidateImagesDir(m_baseDir);
    dropStaleLiveArt(row);

    const auto cached = m_liveArtCache.constFind(liveArtKey(name));
    if (cached != m_liveArtCache.constEnd()) {
        for (const char *key : kLiveArtKeys) {
            const QString url = cached.value().value(key).toString();
            if (!url.isEmpty())
                row[key] = url;
        }
    } else if (row.value("liveArtResolved").toBool() && !name.isEmpty()) {
        // Resolved by a build that kept the answer only in the row itself:
        // adopt it, so the same game showing up in Discover is not asked again.
        QVariantMap art;
        for (const char *key : kLiveArtKeys)
            art[key] = row.value(key).toString();
        art["at"] = QDateTime::currentSecsSinceEpoch();
        art["liveArtVersion"] = kLiveArtMatchVersion;
        m_liveArtCache.insert(liveArtKey(name), art);
        saveLiveArtCache();
    }

    const LiveCoverAnswer grid = liveCoverAnswer(name);
    applyLiveArtFallback(row, legacyRoot, grid.known, grid.url);
    if (!hasLocalCover(row, legacyRoot) && !liveArtCacheIsFresh(name))
        resolveLiveArtwork(name, urgent);
}

void VortexBridge::resolveLiveArtwork(const QString &name, bool urgent) {
    if (name.isEmpty() || liveArtCacheIsFresh(name))
        return;

    const QString key = liveArtKey(name);
    if (m_liveArtAsked.contains(key)) {
        // Queued already: a details page opening on it jumps the line. In
        // flight, or asked and unanswered this session: nothing to do.
        const int at = m_liveArtQueue.indexOf(name);
        if (urgent && at > 0)
            m_liveArtQueue.move(at, 0);
        return;
    }
    m_liveArtAsked.insert(key);
    m_liveArtPending.insert(key);
    if (urgent)
        m_liveArtQueue.prepend(name);
    else
        m_liveArtQueue.append(name);
    pumpLiveArtwork();
}

// A few lookups at once: each is four sequential SteamGridDB requests, and a
// fresh Discover grid is a dozen-plus games all waiting on theirs.
static constexpr int kMaxLiveArtWorkers = 3;

void VortexBridge::pumpLiveArtwork() {
    while (m_liveArtRunning < kMaxLiveArtWorkers && !m_liveArtQueue.isEmpty()) {
        ++m_liveArtRunning;
        const QString name = m_liveArtQueue.takeFirst();

        // Blocking WinHTTP, so off the UI thread like ensureMetadata().
        QThread *thread = QThread::create([this, name]() {
            const SgdbArtUrls sgdb = steamgriddb_art_urls(name.toStdString());
            QVariantMap art;
            art["liveCoverUrl"] = QString::fromStdString(sgdb.grid);
            art["liveHeroUrl"]  = QString::fromStdString(sgdb.hero);
            art["liveLogoUrl"]  = QString::fromStdString(sgdb.logo);
            const bool reachable = sgdb.reachable;
            QMetaObject::invokeMethod(this, [this, name, art, reachable]() {
                // The slot is SteamGridDB's. Steam's probes are cheap HEADs and
                // may sit waiting on IGDB, so they do not hold it.
                --m_liveArtRunning;
                if (reachable)
                    noteLiveCoverAnswer(name, art.value("liveCoverUrl").toString());
                finishLiveArtwork(name, art, reachable);
                pumpLiveArtwork();
            }, Qt::QueuedConnection);
        });
        connect(thread, &QThread::finished, thread, &QThread::deleteLater);
        thread->start();
    }
}

// Fills whatever SteamGridDB had no answer for from Steam's CDN. HEAD, not GET:
// the question is only whether the URL exists, and an old app 404s on
// library_hero.jpg -- a URL QML would otherwise draw as a blank banner.
void VortexBridge::finishLiveArtwork(const QString &name, const QVariantMap &answer,
                                     bool definitive) {
    // SteamGridDB can go on listing an asset its CDN no longer serves. A URL
    // liveArtFailed() found dead is not taken back: the slot goes to Steam's
    // CDN below, or to the fallbacks.
    QVariantMap art = answer;
    const QStringList dead =
        m_liveArtCache.value(liveArtKey(name)).value("deadUrls").toStringList();
    for (const char *key : kLiveArtKeys)
        if (dead.contains(art.value(key).toString()))
            art[key] = QString();

    QVariantMap row = findGameByName(m_recommendationList, name);
    if (row.isEmpty())
        row = savedRowFor(name);
    if (row.isEmpty())
        row = findGameByName(m_browseSnapshots, name);   // a Discover page's game
    if (row.isEmpty())
        row = findGameByName(m_ownedSteamGames, name);   // owned, not installed
    const int appId = row.value("steamAppId").toInt();

    // A Discover page asked before IGDB answered, and SteamGridDB left a gap
    // Steam might fill: hold on until the app id is known.
    if (appId <= 0
        && (art.value("liveHeroUrl").toString().isEmpty()
            || art.value("liveLogoUrl").toString().isEmpty())
        && liveArtAwaitsBrowseAppId(name)) {
        QVariantMap parked;
        parked["name"]       = name;
        parked["art"]        = art;
        parked["definitive"] = definitive;
        m_liveArtAwaitingBrowse.insert(liveArtKey(name), parked);
        return;
    }

    QList<QPair<QString, QString>> probes;   // art key -> URL
    if (appId > 0) {
        if (art.value("liveHeroUrl").toString().isEmpty())
            probes.append({ QStringLiteral("liveHeroUrl"),
                            steamArtUrl(appId, QStringLiteral("library_hero.jpg")) });
        if (art.value("liveLogoUrl").toString().isEmpty())
            probes.append({ QStringLiteral("liveLogoUrl"),
                            steamArtUrl(appId, QStringLiteral("logo.png")) });
    }

    auto done = [this](const QString &name, const QVariantMap &art, bool definitive) {
        applyLiveArtwork(name, art, definitive);
    };

    if (probes.isEmpty()) {
        done(name, art, definitive);
        return;
    }

    if (!m_network)
        m_network = new QNetworkAccessManager(this);

    struct Pending {
        QVariantMap art;
        bool definitive;
        int remaining;
    };
    auto pending = std::make_shared<Pending>(Pending{ art, definitive, int(probes.size()) });

    for (const auto &[key, url] : probes) {
        QNetworkRequest request { QUrl(url) };
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                             QNetworkRequest::NoLessSafeRedirectPolicy);
        QNetworkReply *reply = m_network->head(request);
        connect(reply, &QNetworkReply::finished, this,
                [reply, key, url, name, pending, done]() {
            reply->deleteLater();
            const QNetworkReply::NetworkError error = reply->error();
            if (error == QNetworkReply::NoError
                && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200)
                pending->art[key] = url;
            else if (!isDefinitiveMiss(error))
                pending->definitive = false;   // offline: try again next launch
            if (--pending->remaining == 0)
                done(name, pending->art, pending->definitive);
        });
    }
}

// The open Discover page is on this game and IGDB has not answered yet.
bool VortexBridge::liveArtAwaitsBrowseAppId(const QString &name) const {
    return m_browseDetailsLoading
        && QString::compare(m_browseDetails.value("name").toString(), name,
                            Qt::CaseInsensitive) == 0;
}

// Sends on every parked answer whose page is no longer waiting. `answered` is
// the game IGDB has just described -- its row now holds whatever Steam app id
// there is, so its answer keeps its own verdict. Any other went on without the
// id it waited for (IGDB failed, or the page moved on), so it is not
// definitive and Steam is still asked on a later run.
void VortexBridge::releaseLiveArtAwaitingBrowse(const QString &answered) {
    const QList<QString> keys = m_liveArtAwaitingBrowse.keys();
    for (const QString &key : keys) {
        const QVariantMap parked = m_liveArtAwaitingBrowse.value(key);
        const QString name = parked.value("name").toString();
        if (liveArtAwaitsBrowseAppId(name))
            continue;
        m_liveArtAwaitingBrowse.remove(key);
        const bool definitive = parked.value("definitive").toBool()
            && !answered.isEmpty() && key == liveArtKey(answered);
        finishLiveArtwork(name, parked.value("art").toMap(), definitive);
    }
}

// Same shape as applyResolvedMetadata(): one game can sit in the recommendation
// list and all three saved lists at once. Each saved list that changed is
// written back to disk; the recommendation list is rebuilt every run and only
// needs the emit.
void VortexBridge::applyLiveArtwork(const QString &name, const QVariantMap &art,
                                    bool definitive) {
    m_liveArtPending.remove(liveArtKey(name));

    // Only a complete answer is cached; anything less is asked again on the
    // next launch, with the fallback URLs showing meanwhile.
    if (definitive) {
        QVariantMap entry;
        for (const char *key : kLiveArtKeys)
            entry[key] = art.value(key).toString();
        entry["at"] = QDateTime::currentSecsSinceEpoch();
        entry["liveArtVersion"] = kLiveArtMatchVersion;
        // Kept across answers, so a URL found dead stays refused next launch.
        const QVariant dead = m_liveArtCache.value(liveArtKey(name)).value("deadUrls");
        if (dead.isValid())
            entry["deadUrls"] = dead;
        m_liveArtCache.insert(liveArtKey(name), entry);
        saveLiveArtCache();
    }

    const fs::path legacyRoot = legacyCandidateImagesDir(m_baseDir);
    const LiveCoverAnswer grid = liveCoverAnswer(name);
    auto apply = [&](QVariantList &list) {
        bool changed = false;
        for (QVariant &entry : list) {
            QVariantMap item = entry.toMap();
            if (item.value("matched").toBool())
                continue;
            if (QString::compare(item.value("name").toString(), name,
                                 Qt::CaseInsensitive) != 0)
                continue;

            const QVariantMap before = item;
            dropStaleLiveArt(item);
            for (auto it = art.constBegin(); it != art.constEnd(); ++it) {
                if (!it.value().toString().isEmpty())
                    item[it.key()] = it.value();
            }
            if (definitive) {
                item["liveArtResolved"] = true;
                item["liveArtVersion"] = kLiveArtMatchVersion;
            }
            applyLiveArtFallback(item, legacyRoot, grid.known, grid.url);
            if (item == before)
                continue;
            entry = item;
            changed = true;
        }
        return changed;
    };

    // GameDetails re-runs findGameData() on each of these (GameDetails.qml:191),
    // so emitting is all an already-open page needs to pick the art up.
    if (apply(m_recommendationList))
        emit recommendationListChanged();
    if (apply(m_wishlist)) {
        saveWishlist();
        emit wishlistChanged();
    }
    if (apply(m_favoriteSnapshots)) {
        saveFavoriteSnapshots();
        // Nothing in m_gameList moved, so this must not be gameListChanged:
        // art arriving for an unowned favourite would rebuild the library grid
        // and scroll it back to the top mid-scan.
        emit favoritesChanged();
    }
    if (apply(m_playedLedger)) {
        savePlayedLedger();
        emit playedGamesChanged();
    }
    // Read only when one is wishlisted or hearted, so nothing to emit.
    apply(m_browseSnapshots);

    // An open Discover page on this game: whatever arrived goes up, and the
    // wait is over either way, so IGDB's banner may stand in for the rest. A
    // not-installed game's page asked under its Steam name, kept as
    // liveArtName once IGDB's title replaces it.
    if (browseDetailsAreFor(name)) {
        const QString hero = art.value("liveHeroUrl").toString();
        const QString logo = art.value("liveLogoUrl").toString();
        if (!hero.isEmpty())
            m_browseDetails["bannerUrl"] = hero;
        if (!logo.isEmpty())
            m_browseDetails["logoUrl"] = logo;
        setBrowseCover(m_browseDetails, name);
        m_browseDetails["artPending"] = false;
        emit browseDetailsChanged();
    }
}

void VortexBridge::liveArtFailed(QString name, QString url) {
    if (name.isEmpty() || !url.startsWith(QLatin1String("http")))
        return;

    // Only a URL this cache handed out is its to evict: IGDB's cover, Steam's
    // header or a row's own file failing says nothing about live_artwork.json.
    const auto cached = m_liveArtCache.constFind(liveArtKey(name));
    if (cached == m_liveArtCache.constEnd())
        return;
    bool ours = false;
    for (const char *key : kLiveArtKeys)
        ours = ours || cached.value().value(key).toString() == url;
    if (!ours || m_liveArtDeadChecked.contains(url))
        return;
    m_liveArtDeadChecked.insert(url);

    // An image that would not load says nothing about why. Only the CDN saying
    // the file is gone counts; offline, the cache stays and a later failure
    // asks again.
    if (!m_network)
        m_network = new QNetworkAccessManager(this);
    QNetworkRequest request { QUrl(url) };
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkReply *reply = m_network->head(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, name, url]() {
        reply->deleteLater();
        const QNetworkReply::NetworkError error = reply->error();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (error == QNetworkReply::NoError && status == 200)
            return;   // it is there: a decode hiccup, not a dead link
        if (!isDefinitiveMiss(error)) {
            m_liveArtDeadChecked.remove(url);
            return;
        }

        // Answered again while the HEAD was out: nothing left to evict.
        const QString key = liveArtKey(name);
        const auto it = m_liveArtCache.find(key);
        if (it == m_liveArtCache.end())
            return;
        bool stillCached = false;
        for (const char *k : kLiveArtKeys)
            stillCached = stillCached || it.value().value(k).toString() == url;
        if (!stillCached)
            return;

        // The entry becomes a stub: no URLs and no age, so it is not fresh and
        // the lookup below -- or the next launch's, if that one is cut short --
        // runs; deadUrls keeps SteamGridDB from handing the same link back.
        QStringList dead = it.value().value("deadUrls").toStringList();
        if (!dead.contains(url))
            dead << url;
        // The stub has no age, so liveCoverAnswer() stops counting the grid as
        // known. A dead grid is unknown until the lookup below answers; a dead
        // hero or logo leaves the grid answer standing, so IGDB's cover (or
        // SteamGridDB's grid) is not blanked while the rest is re-asked.
        const QString grid = it.value().value("liveCoverUrl").toString();
        if (grid == url)
            m_liveCoverAnswers.remove(key);
        else if (!m_liveCoverAnswers.contains(key))
            m_liveCoverAnswers.insert(key, grid);
        QVariantMap stub;
        stub["deadUrls"]       = dead;
        stub["at"]             = 0;
        stub["liveArtVersion"] = kLiveArtMatchVersion;
        it.value() = stub;
        saveLiveArtCache();

        vlog::line("Artwork", name.toStdString() + ": cached art is gone ("
                              + url.toStdString() + "), asking SteamGridDB again");
        dropDeadLiveArt(name, url);
        m_liveArtAsked.remove(key);
        resolveLiveArtwork(name, true);
    });
}

// The same lists applyLiveArtwork() writes. The row's other live URLs stay:
// only this one is known to be dead, and the lookup refreshes the rest.
void VortexBridge::dropDeadLiveArt(const QString &name, const QString &url) {
    const fs::path legacyRoot = legacyCandidateImagesDir(m_baseDir);
    const LiveCoverAnswer grid = liveCoverAnswer(name);
    auto strip = [&](QVariantList &list) {
        bool changed = false;
        for (QVariant &entry : list) {
            QVariantMap item = entry.toMap();
            if (item.value("matched").toBool())
                continue;
            if (QString::compare(item.value("name").toString(), name,
                                 Qt::CaseInsensitive) != 0)
                continue;

            bool hit = false;
            for (const char *key : kLiveArtKeys) {
                if (item.value(key).toString() == url) {
                    item.remove(key);
                    hit = true;
                }
            }
            for (const char *slot : { "coverPath", "heroPath", "logoPath" }) {
                if (item.value(slot).toString() == url) {
                    item.remove(slot);
                    hit = true;
                }
            }
            if (!hit)
                continue;
            // Unresolved again, so prepareLiveArtwork() does not adopt the
            // row's leftovers back into the cache.
            item.remove("liveArtResolved");
            applyLiveArtFallback(item, legacyRoot, grid.known, grid.url);
            entry = item;
            changed = true;
        }
        return changed;
    };

    if (strip(m_recommendationList))
        emit recommendationListChanged();
    if (strip(m_wishlist)) {
        saveWishlist();
        emit wishlistChanged();
    }
    if (strip(m_favoriteSnapshots)) {
        saveFavoriteSnapshots();
        emit favoritesChanged();   // not gameListChanged, as in applyLiveArtwork()
    }
    if (strip(m_playedLedger)) {
        savePlayedLedger();
        emit playedGamesChanged();
    }
    strip(m_browseSnapshots);

    bool browse = false;
    for (const char *key : { "bannerUrl", "logoUrl" }) {
        if (m_browseDetails.value(key).toString() == url) {
            m_browseDetails.remove(key);
            browse = true;
        }
    }
    if (m_browseDetails.value("liveCoverUrl").toString() == url) {
        setBrowseCover(m_browseDetails, name);
        browse = true;
    }
    if (browse)
        emit browseDetailsChanged();
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// Favourites / wishlist
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
QVariantList VortexBridge::favoriteGames() const {
    // Owned favourites come from the live game list â€” buildGameMap already
    // sets `status` from get_game_preference().
    QVariantList list;
    QSet<QString> seen;
    //
    // Every row says whether it is installed, the way playedGames() does: the
    // card's PLAY button reads it, and this list mixes library rows with ones
    // that have nothing on the disk to launch.
    for (const QVariant &entry : m_gameList) {
        QVariantMap game = entry.toMap();
        if (game.value("status").toDouble() > 0.0) {
            game["installed"] = true;
            list << game;
            seen.insert(game.value("name").toString().toLower());
        }
    }

    // Then favourites that are not installed. Hearting a Discover pick wrote
    // it to preferences.json (so it did influence the recommender) but it has
    // no row in m_gameList, so before this it could never be displayed
    // anywhere â€” the tab appeared to list only library games.
    //
    // Owned wins on a name clash: once a game is actually installed, the live
    // library entry is better than the snapshot taken when it was hearted.
    // Built on first use only: most favourites are owned and never reach it.
    QVariantList playedByName;

    for (const QVariant &entry : m_favoriteSnapshots) {
        QVariantMap snapshot = entry.toMap();
        const QString name = snapshot.value("name").toString();
        if (name.isEmpty() || seen.contains(name.toLower()))
            continue;
        // Taken out of the library, so it must not come back through the
        // snapshot list -- the heart itself is left alone, so restoring the
        // game restores the favourite with it.
        if (isRemovedName(name))
            continue;
        // The preference file remains the source of truth; a snapshot whose
        // heart was removed elsewhere must not linger.
        if (get_game_preference(name.toStdString()) <= 0.0)
            continue;

        // A game that was played and then uninstalled already has a full row in
        // the played history -- artwork, playtime, developer and genres. That
        // row is both richer and fresher than a snapshot frozen at the moment of
        // the heart click, so it wins here for the same reason the live library
        // row wins above. Without this, hearting from the Played tab replaced
        // the page with the bare snapshot and the art and metadata vanished.
        //
        // playedGames() rather than m_playedLedger: one title can hold several
        // ledger rows (Stellar Blade is both igdb_117170 and local_stellarblade)
        // and only the folded row carries the summed playtime and the source the
        // Played tab itself shows. Reading the ledger directly picked whichever
        // row came first and the totals changed under the heart.
        if (playedByName.isEmpty())
            playedByName = playedGames();

        QVariantMap played = findGameByName(playedByName, name);
        if (!played.isEmpty()) {
            // Presentation from the played row, identity from the snapshot.
            // findGameByName() matches canonically, so the two can spell the
            // title differently ("Stick Fight The Game" against "Stick Fight:
            // The Game"), and preferences.json is keyed on the exact string
            // that was hearted. Carrying the other spelling into the card would
            // send the next heart click to toggle_game_preference() under a
            // name it has never seen, which writes a second entry instead of
            // clearing the first -- the game would refuse to unlike.
            // `installed` comes with the played row as playedGames() set it.
            played["name"]   = name;
            played["status"] = 1.0;
            list << played;
            continue;
        }

        snapshot["installed"] = false;
        list << snapshot;
    }
    return list;
}

fs::path VortexBridge::favoriteSnapshotPath() const {
    return m_baseDir / "favorite_snapshots.json";
}

// Points a snapshot's three art slots at whatever Images/ holds for that name.
//
// Images/ is keyed by name, so a game's artwork can always be found again even
// when no list still carries a row for it. Re-resolving rather than trusting a
// stored value also matters on load: the saved paths are absolute file:// URLs
// and stop working the moment the app is moved to another folder. Same
// reasoning as loadPlayedLedger().
//
// The old CandidateImages/ cache is not consulted: it is deleted, and an
// unowned row gets live URLs from prepareLiveArtwork() instead.
static void bindArtworkFromCache(const fs::path &baseDir, const QString &name,
                                 QVariantMap &item) {
    if (name.isEmpty()) return;

    // "grid" is the cover.
    static const std::pair<const char *, const char *> kArtSlots[] = {
        { "coverPath", "grid" }, { "heroPath", "hero" }, { "logoPath", "logo" }
    };

    const fs::path gameDir =
        baseDir / "Images" / steamgriddb_image_folder_name(name.toStdString());

    for (const auto &slot : kArtSlots) {
        // A favourite that is installed, or was played and then uninstalled,
        // has its full-size art here.
        const QString found = findImagePath(gameDir, slot.second);
        // Nothing on disk leaves whatever the row already had.
        if (!found.isEmpty())
            item[slot.first] = found;
    }
}

void VortexBridge::loadFavoriteSnapshots() {
    m_favoriteSnapshots.clear();

    QFile file(pathToQString(favoriteSnapshotPath()));
    if (!file.open(QIODevice::ReadOnly)) return;

    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isArray()) return;

    for (const QJsonValue &value : doc.array()) {
        if (!value.isObject()) continue;
        QVariantMap entry = value.toObject().toVariantMap();
        const QString name = entry.value("name").toString();
        bindArtworkFromCache(m_baseDir, name, entry);
        prepareLiveArtwork(entry);
        // A row written before snapshots were kept across an un-heart can still
        // be holding placeholders. The resolution cache covers anything a scan
        // has already seen; the rest waits for ensureMetadata() and one lookup.
        if (metadataIsBlank(entry)) {
            const long long id = igdb_cached_id_for(name.toStdString());
            if (id > 0)
                applyGameMetadata(entry, id);
        }
        m_favoriteSnapshots << entry;
    }
}

void VortexBridge::saveFavoriteSnapshots() const {
    QJsonArray array;
    for (const QVariant &entry : m_favoriteSnapshots)
        array.append(QJsonObject::fromVariantMap(entry.toMap()));

    QFile file(pathToQString(favoriteSnapshotPath()));
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        file.write(QJsonDocument(array).toJson(QJsonDocument::Indented));
}

// Keeps a renderable copy of an unowned favourite. Same reasoning as the
// wishlist: the game is absent from m_gameList, so without a snapshot there is
// nothing to draw a card or a details page from â€” and this way the tab still
// works with Postgres stopped and no network.
void VortexBridge::updateFavoriteSnapshot(const QString &name, bool favorited) {
    // Deliberately kept on un-heart rather than removed.
    //
    // favoriteGames() already gates every snapshot on get_game_preference(), so
    // a kept row is invisible the moment the heart comes off -- removing it buys
    // nothing and costs the only copy of the game's art and metadata that
    // survives the recommendations reshuffling past it. Deleting it meant
    // hearting the same game again rebuilt it from a map holding nothing but a
    // name: a blank card, and "Unknown" in every slot on the details page.
    //
    // Added to and never pruned, like the played ledger and for the same
    // reason. resetPreferences() is what empties it.
    for (const QVariant &entry : m_favoriteSnapshots) {
        if (QString::compare(entry.toMap().value("name").toString(),
                             name, Qt::CaseInsensitive) == 0)
            return;
    }

    if (!favorited || !findGameByName(m_gameList, name).isEmpty())
        return;   // un-favourited, or owned and therefore already renderable

    QVariantMap snapshot = findGameByName(m_recommendationList, name);
    if (snapshot.isEmpty())
        snapshot = findGameByName(m_wishlist, name);
    // Played history last: a game hearted from the Played tab is in none of the
    // lists above, and a snapshot holding nothing but a name is not renderable
    // -- which is exactly what emptied the details page. Folded rows, not raw
    // ledger rows, so a title split across two play keys keeps its full total.
    if (snapshot.isEmpty())
        snapshot = findGameByName(playedGames(), name);
    // Hearted from the Browse page: the details it fetched are the only row.
    if (snapshot.isEmpty())
        snapshot = findGameByName(m_browseSnapshots, name);
    if (snapshot.isEmpty())
        snapshot = bareSnapshotFor(name);

    snapshot.remove("score");
    snapshot.remove("reason");
    snapshot.remove("inspiredBy");
    snapshot.remove("section");
    snapshot.remove("similarity");
    snapshot.remove("installed");   // a played row's momentary install state
    snapshot["status"] = 1.0;
    snapshot["addedAt"] = QDateTime::currentDateTime().toString(Qt::ISODate);
    bindArtworkFromCache(m_baseDir, name, snapshot);
    prepareLiveArtwork(snapshot);

    m_favoriteSnapshots << snapshot;
    saveFavoriteSnapshots();
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// Removed games â€” the library minus what the user took out of it
//
// "Remove from library" is not "uninstall": the files stay exactly where they
// are and Steam still knows about the game. All that changes is that the
// launcher stops listing it. The scan rebuilds the library from the disk every
// time, so without a persisted record here the game would be back on the next
// rescan, which is to say within seconds.
//
// Identity is a record rather than a name because none of the three keys is
// sufficient on its own: appid is empty for local games, installDir moves if
// the user moves the folder, and the NAME of a local game is rewritten mid-scan
// when IGDB resolves it (see loadGames pass 2). Matching tries all three.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
fs::path VortexBridge::removedGamesPath() const {
    return m_baseDir / "removed_games.json";
}

void VortexBridge::loadRemovedGames() {
    m_removed.clear();

    QFile file(pathToQString(removedGamesPath()));
    if (!file.open(QIODevice::ReadOnly)) return;

    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isArray()) return;

    for (const QJsonValue &value : doc.array()) {
        if (!value.isObject()) continue;
        const QVariantMap entry = value.toObject().toVariantMap();
        // A record with no identity at all would match everything, which is the
        // one failure mode worth guarding: it would empty the library.
        if (entry.value("name").toString().isEmpty()
            && entry.value("installDir").toString().isEmpty()
            && entry.value("appid").toInt() <= 0)
            continue;
        m_removed << entry;
    }
}

void VortexBridge::saveRemovedGames() const {
    QJsonArray array;
    for (const QVariant &entry : m_removed)
        array.append(QJsonObject::fromVariantMap(entry.toMap()));

    QFile file(pathToQString(removedGamesPath()));
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        file.write(QJsonDocument(array).toJson(QJsonDocument::Indented));
}

// Free function, taking the list by argument: the scan thread filters with a
// snapshot captured at scan start rather than reading the member underneath the
// main thread.
static bool isRemovedIn(const QVariantList &removed, const BridgeGame &bg) {
    if (removed.isEmpty()) return false;

    const QString installDir = QString::fromStdString(bg.installDir.string());
    const std::string canonical = make_canonical(bg.name);

    for (const QVariant &entry : removed) {
        const QVariantMap record = entry.toMap();

        const int appid = record.value("appid").toInt();
        if (appid > 0 && bg.appid > 0)
            { if (appid == bg.appid) return true; continue; }

        const QString dir = record.value("installDir").toString();
        if (!dir.isEmpty() && !installDir.isEmpty()) {
            // Case-insensitive: Windows paths that differ only in case are the
            // same folder, and the two strings come from different scans.
            if (QString::compare(dir, installDir, Qt::CaseInsensitive) == 0)
                return true;
            continue;
        }

        const QString name = record.value("name").toString();
        if (!name.isEmpty()
            && make_canonical(name.toStdString()) == canonical)
            return true;
    }
    return false;
}

bool VortexBridge::isRemovedName(const QString &name) const {
    if (m_removed.isEmpty() || name.isEmpty()) return false;
    const std::string canonical = make_canonical(name.toStdString());
    for (const QVariant &entry : m_removed) {
        const QString stored = entry.toMap().value("name").toString();
        if (!stored.isEmpty()
            && make_canonical(stored.toStdString()) == canonical)
            return true;
    }
    return false;
}

fs::path VortexBridge::wishlistPath() const {
    return m_baseDir / "wishlist.json";
}

void VortexBridge::loadWishlist() {
    m_wishlist.clear();

    QFile file(pathToQString(wishlistPath()));
    if (!file.open(QIODevice::ReadOnly)) return;

    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isArray()) return;

    // Repaired on the way in, exactly as loadFavoriteSnapshots() does: the
    // stored art paths are absolute file:// URLs that break if the app is
    // moved, and a row saved by a build that still rebuilt the entry on a
    // re-add can be holding placeholders. ensureMetadata() covers what the
    // offline cache cannot answer, when the page opens.
    for (const QJsonValue &value : doc.array()) {
        if (!value.isObject()) continue;
        QVariantMap entry = value.toObject().toVariantMap();
        const QString name = entry.value("name").toString();
        bindArtworkFromCache(m_baseDir, name, entry);
        prepareLiveArtwork(entry);
        if (metadataIsBlank(entry)) {
            const long long id = igdb_cached_id_for(name.toStdString());
            if (id > 0)
                applyGameMetadata(entry, id);
        }
        m_wishlist << entry;
    }
}

void VortexBridge::saveWishlist() const {
    QJsonArray array;
    for (const QVariant &entry : m_wishlist)
        array.append(QJsonObject::fromVariantMap(entry.toMap()));

    QFile file(pathToQString(wishlistPath()));
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        file.write(QJsonDocument(array).toJson(QJsonDocument::Indented));
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// Played history
//
// playtime_stats.txt has always held every game that was ever played, including
// ones long since uninstalled -- it is only ever added to. Nothing displayed it:
// the details page reads a total for a game you are already looking at, and you
// can only look at games that still exist. The ledger below is what turns that
// file into something renderable, following wishlist.json and
// favorite_snapshots.json exactly -- an entry with no row in gameList has no
// artwork, no developer and no genres to draw a card from otherwise.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
fs::path VortexBridge::playedLedgerPath() const {
    return m_baseDir / "played_games.json";
}

// The three artwork slots, and the Images/ subfolder each one lives in.
static const std::pair<const char *, const char *> kPlayedArtSlots[] = {
    { "coverPath", "grid" }, { "heroPath", "hero" }, { "logoPath", "logo" }
};

void VortexBridge::loadPlayedLedger() {
    m_playedLedger.clear();

    QFile file(pathToQString(playedLedgerPath()));
    if (!file.open(QIODevice::ReadOnly)) return;

    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isArray()) return;

    const fs::path imageRoot = m_baseDir / "Images";

    for (const QJsonValue &value : doc.array()) {
        if (!value.isObject()) continue;

        QVariantMap entry = value.toObject().toVariantMap();
        const QString name = entry.value("name").toString();
        if (entry.value("key").toString().isEmpty() || name.isEmpty())
            continue;

        // Artwork is re-resolved rather than trusted: the stored value is an
        // absolute file:// URL, so it stops working the moment the app is moved
        // to another folder. What is actually on disk wins, and the stored path
        // is the fallback for the case where Images/ no longer has it --
        // uninstallGame() leaves artwork alone, but removeLocalGameDirectory()
        // deletes it.
        const fs::path gameDir =
            imageRoot / steamgriddb_image_folder_name(name.toStdString());
        for (const auto &slot : kPlayedArtSlots) {
            const QString found = findImagePath(gameDir, slot.second);
            if (!found.isEmpty())
                entry[slot.first] = found;
        }
        prepareLiveArtwork(entry);

        m_playedLedger << entry;
    }
}

void VortexBridge::savePlayedLedger() const {
    QJsonArray array;
    for (const QVariant &entry : m_playedLedger)
        array.append(QJsonObject::fromVariantMap(entry.toMap()));

    QFile file(pathToQString(playedLedgerPath()));
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        file.write(QJsonDocument(array).toJson(QJsonDocument::Indented));
}

// The IGDB id behind a ledger row. An igdb_ key carries it outright; anything
// else has to go through the resolution cache, which is offline and is the same
// mapping the scan used when the game was still installed.
static long long playedIgdbId(const QString &key, const QString &name) {
    if (key.startsWith("igdb_")) {
        const long long id = key.mid(5).toLongLong();
        if (id > 0)
            return id;
    }
    return igdb_cached_id_for(name.toStdString());
}

// One pass over the history for rows written by an older build.
//
// Three things are wrong with them. Rows the stats file seeded carry "Unknown"
// in every metadata slot -- that is all playtime_stats.txt knows -- and nothing
// ever went back over them, so a game uninstalled long ago showed a blank
// details page forever. Rows of any age can carry the dropped-escape spelling
// of a name or a genre. And the oldest carry a playtime label in a format this
// build no longer writes, which the library grid now shows under every card
// rather than only in the badge on the Played tab. Rows that already hold real
// metadata keep it: those came from a live scan, which knows more than the
// caches do.
void VortexBridge::backfillPlayedLedgerMetadata() {
    bool changed = false;

    for (int i = 0; i < m_playedLedger.size(); ++i) {
        QVariantMap entry = m_playedLedger[i].toMap();
        const QVariantMap before = entry;

        // The ledger holds its own copy of the metadata, taken when the row was
        // written, so a row saved before json_read_string() existed keeps the
        // dropped-escape spelling ("Beat u0027em up") even though the caches it
        // came from now read back clean.
        for (const char *key : { "name", "developer", "genres", "tags" }) {
            const QString value = entry.value(key).toString();
            if (value.isEmpty())
                continue;
            const QString repaired = QString::fromStdString(
                json_repair_dropped_escapes(value.toStdString()));
            if (repaired != value)
                entry[key] = repaired;
        }

        // "playtime" is a label derived from "playtimeSeconds", and older builds
        // wrote it in formats formatPlaytimeLabel() never produces -- "5.1
        // Hours" against 18197 seconds, which is 5h 3m, and "2 Minutes" against
        // 170. Every writer since goes through formatPlaytimeLabel(), so only
        // rows that predate it disagree, and re-deriving settles the pair on the
        // seconds: that is the figure the tab sorts and sums on, and the only
        // one of the two that was ever authoritative.
        //
        // Deliberately not extended to idleTime or totalPlaytime. Both are
        // derived too, but neither disagrees with its seconds anywhere in the
        // ledger, and totalPlaytime's input is a sum rather than a stored field
        // -- recomputing it here would be guessing at a problem that does not
        // exist.
        if (entry.contains("playtimeSeconds")) {
            const QString derived =
                formatPlaytimeLabel(entry.value("playtimeSeconds").toLongLong());
            if (entry.value("playtime").toString() != derived)
                entry["playtime"] = derived;
        }

        if (metadataIsBlank(entry)) {
            const long long id = playedIgdbId(entry.value("key").toString(),
                                              entry.value("name").toString());
            if (id > 0)
                applyGameMetadata(entry, id);
        }

        if (entry == before)
            continue;

        m_playedLedger[i] = entry;
        changed = true;
    }

    if (changed)
        savePlayedLedger();
}

// Backfill from playtime_stats.txt for keys the ledger has never seen. Runs on
// every start, not just the first: the stats file is also written by the CLI,
// and a session recorded there while the launcher was closed would otherwise
// never reach the tab.
//
// These entries carry only what the stats file knows -- a name, a total and a
// date. Everything else fills itself in the first time the game is installed
// and scanned, which is when syncPlayedLedger() overwrites the row.
void VortexBridge::seedPlayedLedgerFromStats() {
    QSet<QString> known;
    for (const QVariant &entry : m_playedLedger)
        known.insert(entry.toMap().value("key").toString());

    const fs::path imageRoot = m_baseDir / "Images";
    bool changed = false;

    for (const PlayStat &stat : get_all_play_stats()) {
        if (stat.key.empty() || stat.seconds <= 0)
            continue;

        const QString key = QString::fromStdString(stat.key);
        if (known.contains(key))
            continue;

        // A stats row with no name is unrenderable as anything but its key; that
        // is still better than dropping the history on the floor.
        const QString name =
            QString::fromStdString(stat.name.empty() ? stat.key : stat.name);

        QVariantMap entry;
        entry["key"]  = key;
        entry["name"] = name;

        // The key encodes where the game came from, which is all that is left to
        // go on once it is gone from the disk. An igdb_ key says nothing about
        // its origin -- it is the identity Vortex resolved, not a store.
        if (key.startsWith("steam_")) {
            const int appid = key.mid(6).toInt();
            entry["source"]     = QStringLiteral("Steam");
            entry["appid"]      = appid;
            entry["steamAppId"] = appid;
        } else {
            entry["source"] = key.startsWith("local_") ? QStringLiteral("Local")
                            : key.startsWith("epic_")  ? QStringLiteral("Epic")
                            : key.startsWith("switch_") ? QStringLiteral("Switch")
                            : key.startsWith("3ds_")   ? QStringLiteral("3DS")
                            : key.startsWith("ds_")    ? QStringLiteral("DS")
                            : key.startsWith("ps2_")   ? QStringLiteral("PS2")
                            : key.startsWith("ps1_")   ? QStringLiteral("PS1")
                            : key.startsWith("n64_")   ? QStringLiteral("N64")
                            : key.startsWith("nes_")   ? QStringLiteral("NES")
                            : key.startsWith("snes_")  ? QStringLiteral("SNES")
                            : key.startsWith("a2600_") ? QStringLiteral("Atari 2600")
                            : key.startsWith("a5200_") ? QStringLiteral("Atari 5200")
                            : key.startsWith("a7800_") ? QStringLiteral("Atari 7800")
                            : key.startsWith("jaguar_") ? QStringLiteral("Atari Jaguar")
                            : key.startsWith("genesis_") ? QStringLiteral("Genesis")
                            : key.startsWith("segacd_") ? QStringLiteral("Sega CD")
                            : key.startsWith("sega32x_") ? QStringLiteral("Sega 32X")
                            : key.startsWith("saturn_") ? QStringLiteral("Saturn")
                            : key.startsWith("dreamcast_") ? QStringLiteral("Dreamcast")
                            : key.startsWith("cdi_") ? QStringLiteral("CD-i")
                            : key.startsWith("gb_")    ? QStringLiteral("Game Boy")
                            : key.startsWith("gba_")   ? QStringLiteral("GBA")
                            : key.startsWith("gc_")    ? QStringLiteral("GameCube")
                            : key.startsWith("wii_")   ? QStringLiteral("Wii")
                            : key.startsWith("wiiu_")  ? QStringLiteral("Wii U")
                            : key.startsWith("xbox_")  ? QStringLiteral("Xbox")
                            : key.startsWith("x360_")  ? QStringLiteral("Xbox 360")
                            : key.startsWith("ps3_")   ? QStringLiteral("PS3")
                            : key.startsWith("ps4_")   ? QStringLiteral("PS4")
                            : key.startsWith("psp_")   ? QStringLiteral("PSP")
                            : key.startsWith("vita_")  ? QStringLiteral("PS Vita")
                                                       : QStringLiteral("Unknown");
            entry["appid"]      = 0;
            entry["steamAppId"] = 0;
        }

        // Derived the same way buildGameMap() derives them, so a game that is
        // still installed and one that is gone cannot disagree about how long
        // it was played. These rows are always Vortex's own figures -- the
        // stats file is the only thing left once a game is uninstalled -- so
        // idle always applies here.
        const long long ledgerIdle   = std::min(stat.idle_seconds, stat.seconds);
        const long long ledgerActive = stat.seconds - ledgerIdle;

        entry["playtimeSeconds"] = static_cast<qlonglong>(ledgerActive);
        entry["playtime"]        = formatPlaytimeLabel(ledgerActive);
        entry["idleTime"]        = formatPlaytimeLabel(ledgerIdle);
        entry["idleSeconds"]     = static_cast<qlonglong>(ledgerIdle);
        entry["idleDeducted"]    = true;
        entry["totalPlaytime"]   = formatPlaytimeLabel(stat.seconds);

        const QString lastPlayed = getLastPlayedDate(stat.key, m_baseDir);
        entry["lastPlayed"]   = lastPlayed;
        entry["lastPlayedAt"] = static_cast<qlonglong>(parseDateToEpoch(lastPlayed));

        const fs::path gameDir =
            imageRoot / steamgriddb_image_folder_name(name.toStdString());
        for (const auto &slot : kPlayedArtSlots)
            entry[slot.first] = findImagePath(gameDir, slot.second);

        applyGameMetadata(entry, playedIgdbId(key, name));
        entry["installDir"] = QString();
        entry["status"]     = 0.0;
        entry["matched"]    = false;

        m_playedLedger << entry;
        known.insert(key);
        changed = true;
    }

    if (changed)
        savePlayedLedger();
}

void VortexBridge::syncPlayedLedger() {
    QHash<QString, int> at;
    for (int i = 0; i < m_playedLedger.size(); ++i)
        at.insert(m_playedLedger[i].toMap().value("key").toString(), i);

    bool changed = false;

    for (const QVariant &entry : m_gameList) {
        const QVariantMap game = entry.toMap();
        const QString key = game.value("playKey").toString();
        if (key.isEmpty() || game.value("playtimeSeconds").toLongLong() <= 0)
            continue;

        QVariantMap snapshot = game;
        snapshot["key"] = key;
        // Stored as the game will look once it is gone: no install path, and not
        // matched to anything in the library. playedGames() puts the live values
        // back for as long as the game is actually installed.
        snapshot["installDir"] = QString();
        snapshot["matched"]    = false;
        // Not the live preference. Whether a game is hearted is answered from
        // preferences.json every time the details page asks, and carrying a copy
        // here would rewrite the file on every heart click for no gain.
        snapshot["status"] = 0.0;
        if (game.value("source").toString() == "Steam")
            snapshot["steamAppId"] = game.value("appid");

        const auto found = at.constFind(key);
        if (found == at.constEnd()) {
            at.insert(key, m_playedLedger.size());
            m_playedLedger << snapshot;
            changed = true;
        } else if (m_playedLedger[*found].toMap() != snapshot) {
            m_playedLedger[*found] = snapshot;
            changed = true;
        }
    }

    if (changed)
        savePlayedLedger();

    // Emitted either way: a game that was uninstalled since the last scan adds
    // nothing to the ledger, but it does change what the tab has to draw --
    // its row loses the INSTALLED badge and stops being launchable.
    emit playedGamesChanged();
}

void VortexBridge::dropPlayedKey(const QString &key) {
    bool changed = false;
    for (int i = m_playedLedger.size() - 1; i >= 0; --i) {
        if (m_playedLedger[i].toMap().value("key").toString() == key) {
            m_playedLedger.removeAt(i);
            changed = true;
        }
    }
    if (changed)
        savePlayedLedger();
}

// Everything ever played, live rows first so an installed game keeps its real
// install path and a working Play button. Computed on demand for the same
// reason favoriteGames() is: the alternative is a cached list that goes stale
// the moment a scan updates a row in place.
QVariantList VortexBridge::playedGames() const {
    QVariantList merged;
    QHash<QString, int> byName;   // canonical name -> index in merged
    QSet<QString> liveKeys;
    // The row each title's hours on a Steam app were taken from. A Steam game is
    // often filed under two keys -- its Steam number, and the IGDB id it was
    // matched to later -- and both rows hold the same game's running total, so
    // adding them up doubled it.
    QHash<QString, QHash<int, QVariantMap>> steamRows;

    // One title, one card. playtime_stats.txt really does hold the same game
    // under two keys -- "Dungeon Village" is both igdb_27038 and igdb_19814,
    // from the title resolving differently on two different scans -- and two
    // identical cards side by side reads as a bug rather than as history.
    auto fold = [&](const QVariantMap &item) {
        const QString canonical = QString::fromStdString(
            make_canonical(item.value("name").toString().toStdString()));

        qlonglong seconds = item.value("playtimeSeconds").toLongLong();
        const int appId = item.value("appid").toInt();
        if (appId > 0) {
            QHash<int, QVariantMap> &rows = steamRows[canonical];
            const auto counted = rows.constFind(appId);
            if (counted == rows.constEnd()) {
                rows.insert(appId, item);
            } else {
                // The installed copy's figure, else Vortex's own with idle
                // taken out, else the larger: the later of two snapshots.
                const qlonglong had = counted->value("playtimeSeconds").toLongLong();
                const bool own = item.value("idleDeducted").toBool();
                const bool hadOwn = counted->value("idleDeducted").toBool();
                const bool better = !counted->value("installed").toBool()
                                    && (own != hadOwn ? own : seconds > had);
                if (better)
                    rows.insert(appId, item);
                seconds = better ? seconds - had : 0;
            }
        }

        const auto found = byName.constFind(canonical);
        if (found == byName.constEnd()) {
            byName.insert(canonical, merged.size());
            merged << item;
            return;
        }

        const QVariantMap kept = merged[*found].toMap();

        // The installed copy owns the metadata -- it has the current artwork and
        // the resolved IGDB details -- but the totals are the sum of both, and
        // the date is whichever is later.
        QVariantMap winner = kept.value("installed").toBool() ? kept : item;
        winner["playtimeSeconds"] =
            kept.value("playtimeSeconds").toLongLong() + seconds;
        winner["playtime"] = formatPlaytimeLabel(
            winner.value("playtimeSeconds").toLongLong());
        // Says what the hours above are, so it comes from the row they do.
        if (appId > 0)
            winner["idleDeducted"] =
                steamRows[canonical].value(appId).value("idleDeducted").toBool();
        winner["installed"] = kept.value("installed").toBool()
                              || item.value("installed").toBool();

        const QVariantMap &later =
            item.value("lastPlayedAt").toLongLong()
                > kept.value("lastPlayedAt").toLongLong() ? item : kept;
        winner["lastPlayedAt"] = later.value("lastPlayedAt");
        winner["lastPlayed"]   = later.value("lastPlayed");

        merged[*found] = winner;
    };

    for (const QVariant &entry : m_gameList) {
        QVariantMap game = entry.toMap();
        if (game.value("playtimeSeconds").toLongLong() <= 0)
            continue;
        liveKeys.insert(game.value("playKey").toString());
        game["installed"] = true;
        fold(game);
    }

    for (const QVariant &entry : m_playedLedger) {
        QVariantMap item = entry.toMap();
        if (liveKeys.contains(item.value("key").toString()))
            continue;
        // m_gameList above is already filtered; the ledger is not, and it holds
        // a row for every game that was ever played -- including the one just
        // removed, which would otherwise reappear here as "uninstalled".
        if (isRemovedName(item.value("name").toString()))
            continue;
        // Marked played by hand while installed: the live row has the real
        // install path and a working Play button, so it stands in for the
        // snapshot taken at the click -- keeping the marker and its date.
        if (item.value("manual").toBool()) {
            QVariantMap live = findGameByName(m_gameList, item.value("name").toString());
            if (!live.isEmpty()) {
                live["installed"] = true;
                live["manual"]    = true;
                live["addedAt"]   = item.value("addedAt");
                // Its hours are in already, from m_gameList above.
                if (liveKeys.contains(live.value("playKey").toString()))
                    live["playtimeSeconds"] = 0;
                fold(live);
                continue;
            }
        }
        item["installed"] = false;
        // Uninstalled, so the details page must not offer Play or Uninstall --
        // launchGameFrom() and uninstallGame() both search m_internalGames and
        // would return without a word. isOwned reads this.
        item["matched"] = false;
        fold(item);
    }

    // Most recently played first, then the biggest total, then the title. The
    // date alone is not enough to order by: everything that is not a Steam game
    // only knows the DAY it was last played (see parseDateToEpoch).
    //
    // A game marked played by hand has no date of its own, so it sorts by when
    // it was marked -- otherwise "Add to Played" would drop it at the bottom of
    // the tab, where nobody would see that the click worked.
    const auto sortAt = [](const QVariantMap &item) {
        const qlonglong at = item.value("lastPlayedAt").toLongLong();
        return at > 0 ? at : item.value("addedAt").toLongLong();
    };
    std::sort(merged.begin(), merged.end(),
              [&sortAt](const QVariant &a, const QVariant &b) {
        const QVariantMap x = a.toMap();
        const QVariantMap y = b.toMap();

        const qlonglong xAt = sortAt(x);
        const qlonglong yAt = sortAt(y);
        if (xAt != yAt) return xAt > yAt;

        const qlonglong xSec = x.value("playtimeSeconds").toLongLong();
        const qlonglong ySec = y.value("playtimeSeconds").toLongLong();
        if (xSec != ySec) return xSec > ySec;

        return QString::compare(x.value("name").toString(),
                                y.value("name").toString(),
                                Qt::CaseInsensitive) < 0;
    });

    // Tagged here rather than stored on the ledger rows: one title can sit
    // under several keys, and the mark belongs to the title.
    if (!m_finished.isEmpty()) {
        for (QVariant &entry : merged) {
            QVariantMap item = entry.toMap();
            const QString canonical = QString::fromStdString(
                make_canonical(item.value("name").toString().toStdString()));
            if (m_finished.contains(canonical)) {
                item["finished"] = true;
                entry = item;
            }
        }
    }

    return merged;
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// Finished games -- finished_games.json, [{ "name", "finishedAt" }].
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
void VortexBridge::loadFinished() {
    m_finished.clear();
    QFile file(pathToQString(m_baseDir / "finished_games.json"));
    if (!file.open(QIODevice::ReadOnly)) return;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isArray()) return;
    for (const QJsonValue &value : doc.array()) {
        const QJsonObject obj = value.toObject();
        const QString name = obj.value("name").toString();
        if (name.isEmpty()) continue;
        m_finished.insert(QString::fromStdString(make_canonical(name.toStdString())),
                          static_cast<qlonglong>(obj.value("finishedAt").toDouble()));
    }
}

void VortexBridge::saveFinished() const {
    QJsonArray array;
    for (auto it = m_finished.constBegin(); it != m_finished.constEnd(); ++it) {
        QJsonObject obj;
        obj["name"]       = it.key();
        obj["finishedAt"] = static_cast<double>(it.value());
        array.append(obj);
    }
    QFile file(pathToQString(m_baseDir / "finished_games.json"));
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        file.write(QJsonDocument(array).toJson(QJsonDocument::Indented));
}

bool VortexBridge::isFinished(QString name) const {
    name = name.trimmed();
    if (name.isEmpty()) return false;
    return m_finished.contains(QString::fromStdString(make_canonical(name.toStdString())));
}

bool VortexBridge::toggleFinished(QString name) {
    name = name.trimmed();
    if (name.isEmpty()) return false;
    const QString canonical = QString::fromStdString(make_canonical(name.toStdString()));

    bool nowFinished;
    if (m_finished.remove(canonical)) {
        nowFinished = false;
    } else {
        m_finished.insert(canonical, QDateTime::currentSecsSinceEpoch());
        nowFinished = true;
        // A finished game was played. togglePlayed() emits playedGamesChanged.
        if (playedState(name) == QLatin1String("none"))
            togglePlayed(name);
    }
    saveFinished();
    emit finishedChanged();
    emit playedGamesChanged();
    return nowFinished;
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// App settings â€” a general object, so later toggles do not each grow a file.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
fs::path VortexBridge::settingsPath() const {
    return m_baseDir / "settings.json";
}

void VortexBridge::loadSettings() {
    // Absent, empty and malformed all mean "defaults", exactly as loadWishlist
    // treats a missing file. A settings file is the last thing that should be
    // able to stop the launcher starting.
    QFile file(pathToQString(settingsPath()));
    if (!file.open(QIODevice::ReadOnly)) return;

    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject()) return;

    const QJsonObject object = doc.object();
    if (object.contains("curatedOnly"))
        m_curatedOnly = object.value("curatedOnly").toBool(false);
    if (object.contains("ignorePlayedGames"))
        m_ignorePlayedGames = object.value("ignorePlayedGames").toBool(false);
    if (object.contains("ignoreLikedGames"))
        m_ignoreLikedGames = object.value("ignoreLikedGames").toBool(false);
    if (object.contains("enabledPlatforms")) {
        // Validated against platforms.json, so an id a later build retired
        // drops out instead of being passed to recommend.py forever.
        for (const QJsonValue &value : object.value("enabledPlatforms").toArray()) {
            const QString id = value.toString();
            if (m_platformIds.contains(id) && !m_enabledPlatforms.contains(id))
                m_enabledPlatforms << id;
        }
    } else if (object.value("includeAllPlatforms").toBool(false)) {
        // Migration from the single "Include all platforms" switch: it meant
        // every platform, so every box starts ticked. Untick from there.
        m_enabledPlatforms = QStringList(m_platformIds.cbegin(), m_platformIds.cend());
        m_enabledPlatforms.sort();
    }
    if (object.contains("reserveDiscoverSlots"))
        m_reserveDiscoverSlots = object.value("reserveDiscoverSlots").toBool(true);
    if (object.contains("reservedDiscoverSlotCount"))
        m_reservedDiscoverSlotCount =
            std::clamp(object.value("reservedDiscoverSlotCount").toInt(3), 1, 6);
    if (object.contains("useSteamPlaytime"))
        m_useSteamPlaytime = object.value("useSteamPlaytime").toBool(false);
    m_runInTray = object.value("runInTray").toBool(false);
    m_startWithWindows = object.value("startWithWindows").toBool(false);
    m_fullCatalogFetched = object.value("fullCatalogFetched").toBool(false);
    m_fullCatalogAttempts = object.value("fullCatalogAttempts").toInt(0);
    if (object.contains("trailersStartMuted"))
        m_trailersStartMuted = object.value("trailersStartMuted").toBool(false);
    if (object.contains("trailerQuality"))
        m_trailerQuality = std::clamp(object.value("trailerQuality").toInt(0), 0, 4320);
    if (object.contains("cardScale"))
        m_cardScale = std::clamp(object.value("cardScale").toDouble(0.85), 0.7, 1.2);
    if (object.contains("hideCardTitles"))
        m_hideCardTitles = object.value("hideCardTitles").toBool(true);
    m_sideMenuOpen = object.value("sideMenuOpen").toBool(true);
    m_classicGamePage = object.value("classicGamePage").toBool(false);
    // Saved as upcomingHypedOnly while it covered the Upcoming rail alone.
    if (object.contains("browseHypedOnly"))
        m_browseHypedOnly = object.value("browseHypedOnly").toBool(true);
    else if (object.contains("upcomingHypedOnly"))
        m_browseHypedOnly = object.value("upcomingHypedOnly").toBool(true);
    if (object.contains("aiSlopFilter"))
        m_aiSlopFilter = object.value("aiSlopFilter").toBool(true);
    m_aiSlopMarks.clear();
    for (const QJsonValue &mark : object.value("aiSlopMarks").toArray()) {
        const QJsonObject entry = mark.toObject();
        const qlonglong id = entry.value("igdbId").toVariant().toLongLong();
        const QString name = entry.value("name").toString();
        if (id > 0 || !name.isEmpty())
            m_aiSlopMarks << QVariantMap{ { "igdbId", id }, { "name", name } };
    }
    m_aiSlopAllowed.clear();
    for (const QJsonValue &allowed : object.value("aiSlopAllowed").toArray()) {
        const QJsonObject entry = allowed.toObject();
        const int steamAppId = entry.value("steamAppId").toInt();
        const qlonglong igdbId = entry.value("igdbId").toVariant().toLongLong();
        if (steamAppId > 0 || igdbId > 0)
            m_aiSlopAllowed << QVariantMap{ { "steamAppId", steamAppId }, { "igdbId", igdbId },
                                            { "name", entry.value("name").toString() },
                                            { "why", entry.value("why").toString() } };
    }
    m_browseFoldedRails.clear();
    for (const QJsonValue &rail : object.value("browseFoldedRails").toArray())
        if (rail.isString() && !m_browseFoldedRails.contains(rail.toString()))
            m_browseFoldedRails << rail.toString();
    if (object.contains("showUninstalled"))
        m_showUninstalled = object.value("showUninstalled").toBool(false);
    // Which WebEngine profile holds each account's session, and whether it was
    // live last time -- the sessions themselves are in SteamLogin.qml's
    // profiles, and nothing here can act as an account.
    if (object.contains("steamSessions")) {
        m_steamSessions = object.value("steamSessions").toObject();
        m_steamLegacyProfile = object.value("steamLegacyProfile").toString();
    } else if (object.contains("steamSignedIn")) {
        // Before sessions were per account: one profile, account unknown.
        // Asked once, even if it was marked expired -- it may only have
        // needed its short-lived cookie refreshing.
        m_steamLegacyProfile = QStringLiteral("VortexSteam");
    }
    // Also a flag only: Legendary keeps the Epic session in its own folder.
    if (object.contains("epicSignedIn"))
        m_epicSignedIn = object.value("epicSignedIn").toBool(false);
}

void VortexBridge::saveSettings() const {
    QJsonObject object;
    object["curatedOnly"] = m_curatedOnly;
    object["ignorePlayedGames"] = m_ignorePlayedGames;
    object["ignoreLikedGames"] = m_ignoreLikedGames;
    // Replaces the old "includeAllPlatforms" key, which saving drops; the
    // migration in loadSettings() only ever reads it once.
    object["enabledPlatforms"] = QJsonArray::fromStringList(m_enabledPlatforms);
    object["reserveDiscoverSlots"] = m_reserveDiscoverSlots;
    object["reservedDiscoverSlotCount"] = m_reservedDiscoverSlotCount;
    // stats_manager::use_steam_playtime() reads this same key straight off disk,
    // so the CLI shows whichever total the launcher is showing.
    object["useSteamPlaytime"] = m_useSteamPlaytime;
    // VortexTray.exe reads runInTray straight off disk (read_settings_flag) and
    // exits when it is off, so a stale Run entry cannot keep it alive.
    object["runInTray"] = m_runInTray;
    object["startWithWindows"] = m_startWithWindows;
    object["fullCatalogFetched"] = m_fullCatalogFetched;
    object["fullCatalogAttempts"] = m_fullCatalogAttempts;
    object["trailersStartMuted"] = m_trailersStartMuted;
    object["trailerQuality"] = m_trailerQuality;
    object["cardScale"] = m_cardScale;
    object["hideCardTitles"] = m_hideCardTitles;
    object["sideMenuOpen"] = m_sideMenuOpen;
    object["classicGamePage"] = m_classicGamePage;
    object["browseHypedOnly"] = m_browseHypedOnly;
    object["browseFoldedRails"] = QJsonArray::fromStringList(m_browseFoldedRails);
    object["aiSlopFilter"] = m_aiSlopFilter;
    object["aiSlopMarks"] = QJsonArray::fromVariantList(m_aiSlopMarks);
    object["aiSlopAllowed"] = QJsonArray::fromVariantList(m_aiSlopAllowed);
    object["showUninstalled"] = m_showUninstalled;
    object["steamSessions"] = m_steamSessions;
    if (!m_steamLegacyProfile.isEmpty())
        object["steamLegacyProfile"] = m_steamLegacyProfile;
    object["epicSignedIn"] = m_epicSignedIn;

    QFile file(pathToQString(settingsPath()));
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        file.write(QJsonDocument(object).toJson(QJsonDocument::Indented));
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// setCuratedOnly â€” "only well-known games" toggle from the settings panel.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
void VortexBridge::setCuratedOnly(bool enabled) {
    if (enabled == m_curatedOnly)
        return;
    m_curatedOnly = enabled;
    saveSettings();
    emit curatedOnlyChanged();
    // Re-rank only. The filter narrows the candidate pool inside recommend.py;
    // nothing about the installed set has changed, so a disk rescan here would
    // cost seconds for an identical library section.
    loadRecommendations();
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// setIgnorePlayedGames â€” "ignore games you've played" toggle from the settings
// panel. Only the profile is affected: recommend.py still excludes the played
// set from the candidates, so this never starts recommending games back.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
void VortexBridge::setIgnorePlayedGames(bool enabled) {
    if (enabled == m_ignorePlayedGames)
        return;
    m_ignorePlayedGames = enabled;
    saveSettings();
    emit ignorePlayedGamesChanged();
    // Re-rank only, for the same reason setCuratedOnly() does: the profile is
    // rebuilt inside recommend.py and nothing on disk has changed.
    loadRecommendations();
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// setIgnoreLikedGames â€” "ignore games you've liked" toggle. The counterpart to
// setIgnorePlayedGames, and identical in every respect but which half of the
// profile it drops. Hearted games stay out of the candidates either way.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
void VortexBridge::setIgnoreLikedGames(bool enabled) {
    if (enabled == m_ignoreLikedGames)
        return;
    m_ignoreLikedGames = enabled;
    saveSettings();
    emit ignoreLikedGamesChanged();
    loadRecommendations();
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// loadPlatformGroups â€” the platform picker's checkboxes, from the same
// analytics/platforms.json recommend.py reads, so a checkbox and the filter it
// drives can never disagree. A missing or broken file leaves the picker empty
// and the launcher PC-only, which is the safe failure.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
void VortexBridge::loadPlatformGroups() {
    m_platformGroups.clear();
    m_platformIds.clear();

    QFile file(pathToQString(analyticsDir(m_baseDir) / "platforms.json"));
    if (!file.open(QIODevice::ReadOnly)) {
        vlog::line("Settings", "platforms.json not found; the platform picker is empty");
        emit platformGroupsChanged();
        return;
    }
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();

    const QJsonArray groups = root.value("groups").toArray();
    for (int g = 0; g < groups.size(); ++g) {
        const QJsonObject group = groups.at(g).toObject();
        QVariantList entries;
        for (const QJsonValue &value : group.value("entries").toArray()) {
            const QJsonObject entry = value.toObject();
            const QString id = entry.value("id").toString();
            if (id.isEmpty()) continue;
            entries << QVariantMap{ { "id", id },
                                    { "label", entry.value("label").toString(id) },
                                    { "short", entry.value("short").toString(id) } };
            m_platformIds.insert(id);
        }
        // "Other platforms" closes the last group rather than standing alone:
        // one box would make a lonely group of its own.
        if (g == groups.size() - 1) {
            const QJsonObject other = root.value("other").toObject();
            const QString id = other.value("id").toString(QStringLiteral("__other__"));
            entries << QVariantMap{ { "id", id },
                                    { "label", other.value("label").toString("Other platforms") },
                                    { "short", other.value("short").toString("Other") } };
            m_platformIds.insert(id);
        }
        m_platformGroups << QVariantMap{ { "title", group.value("title").toString() },
                                         { "entries", entries } };
    }
    emit platformGroupsChanged();
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// The platform picker. Nothing ticked: recommend.py drops every non-PC catalog
// row before ranking and the PC recommendations are exactly what they were
// before the picker existed. Something ticked: those platforms fill the "ON
// YOUR PLATFORMS" row (and the reserved Discover slots) -- once the catalog
// has them. Every download now fetches all platforms, but a catalog from an
// older build may be PC-only: the run this triggers then reports
// catalog_non_pc_rows = 0 and maybeAutoFetchCatalog() downloads the rest.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
void VortexBridge::applyEnabledPlatforms(QStringList ids) {
    QStringList clean;
    for (const QString &id : ids) {
        if (m_platformIds.contains(id) && !clean.contains(id))
            clean << id;
    }
    clean.sort();
    QStringList current = m_enabledPlatforms;
    current.sort();
    if (clean == current)
        return;

    const bool firstTicked = m_enabledPlatforms.isEmpty() && !clean.isEmpty();
    m_enabledPlatforms = clean;
    saveSettings();
    emit enabledPlatformsChanged();
    // The six-hour retry window exists to stop a failing fetch being retried
    // on every heart. Ticking the first platform is a deliberate request for a
    // different catalog, not a retry, so it must not wait behind one.
    if (firstTicked)
        m_catalogAutoFetchClock.invalidate();
    loadRecommendations();
}

void VortexBridge::setPlatformEnabled(const QString &id, bool enabled) {
    QStringList ids = m_enabledPlatforms;
    if (enabled) ids << id;
    else ids.removeAll(id);
    applyEnabledPlatforms(ids);
}

void VortexBridge::setEnabledPlatforms(const QStringList &ids) {
    applyEnabledPlatforms(ids);
}

void VortexBridge::setReserveDiscoverSlots(bool enabled) {
    if (enabled == m_reserveDiscoverSlots)
        return;
    m_reserveDiscoverSlots = enabled;
    saveSettings();
    emit reserveDiscoverSlotsChanged();
    // Nothing to re-rank when no platform is ticked: the flag is not passed.
    if (!m_enabledPlatforms.isEmpty())
        loadRecommendations();
}

void VortexBridge::setReservedDiscoverSlotCount(int count) {
    count = std::clamp(count, 1, 6);  // 6 = MAX_RESERVED in recommend.py
    if (count == m_reservedDiscoverSlotCount)
        return;
    m_reservedDiscoverSlotCount = count;
    saveSettings();
    emit reservedDiscoverSlotCountChanged();
    if (!m_enabledPlatforms.isEmpty() && m_reserveDiscoverSlots)
        loadRecommendations();
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// setUseSteamPlaytime â€” "use Steam's own playtime" toggle from the settings
// panel. Changes which figure Steam games display, nothing else: the baseline
// import and the idle tracking run in both positions, so this can be flipped
// back and forth without losing a session or double counting one.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
void VortexBridge::setUseSteamPlaytime(bool enabled) {
    if (enabled == m_useSteamPlaytime)
        return;
    m_useSteamPlaytime = enabled;
    saveSettings();
    emit useSteamPlaytimeChanged();

    // Rebuild rather than re-rank, and no rescan: every number this changes is
    // already on disk, and the recommender was never given either of them.
    // refreshGameList() re-syncs the Played ledger on its way through.
    refreshGameList();
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// Background tracking -- VortexTray.exe. See source/tray_main.cpp.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
static const char *kRunKey = "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const char *kRunValue = "VortexTray";

void VortexBridge::setRunInTray(bool enabled) {
    if (enabled == m_runInTray)
        return;
    m_runInTray = enabled;
    saveSettings();
    if (enabled)
        updateWatchlist();
    applyStartWithWindows();
    vlog::line("Settings", std::string("keep tracking in the system tray: ") +
                               (enabled ? "on" : "off"));
    emit runInTrayChanged();
}

void VortexBridge::setStartWithWindows(bool enabled) {
    if (enabled == m_startWithWindows)
        return;
    m_startWithWindows = enabled;
    saveSettings();
    applyStartWithWindows();
    vlog::line("Settings", std::string("start tray with Windows: ") +
                               (enabled ? "on" : "off"));
    emit startWithWindowsChanged();
}

void VortexBridge::applyStartWithWindows() const {
    QSettings run(QString::fromLatin1(kRunKey), QSettings::NativeFormat);
    const QString tray = QDir::toNativeSeparators(
        QCoreApplication::applicationDirPath() + "/VortexTray.exe");
    if (m_runInTray && m_startWithWindows && QFileInfo::exists(tray)) {
        const QString value = "\"" + tray + "\"";
        if (run.value(kRunValue).toString() != value)
            run.setValue(kRunValue, value);
    } else if (run.contains(kRunValue)) {
        // Only ours: another install's entry is left to that install.
        const QString current = run.value(kRunValue).toString();
        if (current.contains(tray, Qt::CaseInsensitive))
            run.remove(kRunValue);
    }
}

// The tray leaves as soon as the launcher opens (LibraryWatch asks it to), and
// its last sweep can record a game that had only just closed -- after this
// launcher read the stats file. When it has gone, the rows are rebuilt and
// synced.
void VortexBridge::watchForTrayExit() {
    const auto trayRunning = []() {
        HANDLE mutex = OpenMutexW(SYNCHRONIZE, FALSE, L"Local\\Vortex.Tray");
        if (!mutex)
            return false;
        CloseHandle(mutex);
        return true;
    };
    if (!trayRunning())
        return;
    vlog::line("Tray", "VortexTray.exe is running -- waiting for it to hand over");
    m_trayWaitTimer = new QTimer(this);
    m_trayWaitTimer->setInterval(1000);
    connect(m_trayWaitTimer, &QTimer::timeout, this, [this, trayRunning]() {
        // A scan in progress reads the stats file itself, and its own sync
        // runs afterwards; wait for it rather than sync alongside it.
        if (trayRunning() || m_isLoading)
            return;
        m_trayWaitTimer->stop();
        m_trayWaitTimer->deleteLater();
        m_trayWaitTimer = nullptr;
        vlog::line("Tray", "VortexTray.exe has handed over -- refreshing playtime");
        loadUnassignedSessions();
        if (!m_internalGames.empty()) {
            refresh_steam_playtime();
            refreshPlayedRows({});
            syncPlayData(SyncIfMaterial);
        }
    });
    m_trayWaitTimer->start();
}

static QString formatSessionWhen(std::time_t start) {
    return QDateTime::fromSecsSinceEpoch(static_cast<qint64>(start))
        .toString(QStringLiteral("ddd d MMM, HH:mm"));
}

void VortexBridge::loadUnassignedSessions() {
    QVariantList list;
    for (const UnassignedSession &s : read_unassigned_sessions()) {
        QVariantMap row;
        row["exe"] = QString::fromStdString(s.exe);
        row["start"] = static_cast<qlonglong>(s.start);
        row["end"] = static_cast<qlonglong>(s.end);
        row["idle"] = static_cast<qlonglong>(s.idle_seconds);
        row["duration"] = formatPlaytimeLabel(static_cast<long long>(s.end - s.start));
        row["when"] = formatSessionWhen(s.start);
        QVariantList candidates;
        for (const auto &[key, name] : s.candidates)
            candidates << QVariantMap{{"key", QString::fromStdString(key)},
                                      {"name", QString::fromStdString(name)}};
        row["candidates"] = candidates;
        list << row;
    }
    if (list == m_unassignedSessions)
        return;
    m_unassignedSessions = list;
    emit unassignedSessionsChanged();
}

void VortexBridge::assignSession(int index, QString key) {
    if (index < 0 || index >= m_unassignedSessions.size())
        return;
    const QVariantMap row = m_unassignedSessions.at(index).toMap();
    const std::string exe = row.value("exe").toString().toStdString();
    const std::time_t start = static_cast<std::time_t>(row.value("start").toLongLong());
    const std::time_t end = static_cast<std::time_t>(row.value("end").toLongLong());

    QString name;
    for (const QVariant &c : row.value("candidates").toList())
        if (c.toMap().value("key").toString() == key)
            name = c.toMap().value("name").toString();

    // Removed first: should recording fail half-way, the prompt must not come
    // back and record it a second time.
    remove_unassigned_session(exe, start, end);
    if (!key.isEmpty() && !name.isEmpty()) {
        record_play_session(key.toStdString(), name.toStdString(), start, end,
                            row.value("idle").toLongLong());
        vlog::item("Tray", name.toStdString(), vlog::Status::Ok,
                   exe + " session assigned by hand: " +
                       vlog::duration(static_cast<long long>(end - start)));
    } else {
        vlog::line("Tray", exe + " session dropped: not one of the library's games");
    }
    loadUnassignedSessions();
    // Before the library has loaded the scan reads the stats file itself.
    if (!key.isEmpty() && !name.isEmpty() && !m_internalGames.empty() && !m_isLoading) {
        refreshGameList();
        resyncPlayData();
    }
}

void VortexBridge::resyncPlayData() { syncPlayData(SyncAlwaysRank); }

// One at a time. The script's MATERIAL=1 describes the sessions that run
// inserted, so two racing could each report on the other's; those that arrive
// meanwhile are folded into one more run, and every run re-ranks on its own
// verdict.
void VortexBridge::syncPlayData(int flags, const QSet<QString> &judgeKeys,
                                const QDateTime &judgeSince) {
    if (m_syncRunning) {
        m_syncQueued = std::max(m_syncQueued, 0) | flags;
        m_syncQueuedJudge.unite(judgeKeys);
        if (judgeSince.isValid() &&
            (!m_syncQueuedSince.isValid() || judgeSince < m_syncQueuedSince))
            m_syncQueuedSince = judgeSince;
        return;
    }
    m_syncRunning = true;

    // The sessions just recorded. The library scan runs this script on its own
    // and may take them in first, so "this run inserted nothing that counts"
    // (MATERIAL=0) does not mean they were too short; SESSION= says that.
    QStringList judgeArgs;
    for (const QString &key : judgeKeys)
        judgeArgs << "--judge-key" << key;
    if (!judgeArgs.isEmpty() && judgeSince.isValid())
        judgeArgs << "--judge-since" << judgeSince.toString("yyyy-MM-dd HH:mm:ss");

    const fs::path baseDir = m_baseDir;
    const std::vector<BridgeGame> games = m_internalGames;
    QThread *thread = QThread::create([this, baseDir, games, flags, judgeArgs]() {
        // Only for an edit. The export dates imported history by the game's
        // last session, so rewriting it as each one ends retracts and
        // re-derives that history -- which the script calls MATERIAL, and
        // every short run would reshuffle the recommendations.
        if (flags & SyncAlwaysRank)
            writeInstalledGames(baseDir, games);
        const char *category = (flags & SyncSession) ? "Play" : "Playtime";
        bool syncOk = false;
        bool material = false;
        bool sessionTooShort = false;
        if (const std::optional<fs::path> syncScript =
                existingPath(analyticsDir(baseDir) / "sync_local_data.py")) {
            QString syncError, syncOutput;
            syncOk = runPythonScript(*syncScript, &syncError, &syncOutput, judgeArgs);
            // sync reports whether what it just took in could actually move the
            // ranking. A short session (under 10 minutes) counts neither for
            // nor against a game, so re-running would only reshuffle the list
            // for no reason.
            material = syncOk && syncOutput.contains("MATERIAL=1");
            vlog::item(category, "sync_local_data.py",
                       syncOk ? vlog::Status::Ok : vlog::Status::Fail,
                       syncOk ? syncOutput.trimmed().remove('\r').replace('\n', " | ").toStdString()
                              : (syncError.isEmpty() ? "no output" : syncError.toStdString()));
            // Decided by is_material() in sync_local_data.py, using the bands in
            // interest.py. Reported here rather than recomputed: two
            // definitions of "counted" would drift apart.
            if (syncOk && (flags & SyncSession)) {
                // SESSION= is about the sessions just recorded; absent when
                // none of them could be found in the log.
                const bool judged = syncOutput.contains("SESSION=");
                const bool counts = syncOutput.contains("SESSION=1");
                sessionTooShort = judged && !counts && !material;
                const char *verdict =
                    !judged ? (material ? "play data changed -- re-ranking recommendations"
                                        : "no new play data that could change recommendations")
                    : counts ? (material ? "session counted -- re-ranking recommendations"
                                         // Every path that syncs re-ranks after
                                         // taking in a session that counts; the
                                         // scan's sync does unconditionally.
                                         : "session counted -- an earlier sync already took "
                                           "it in and re-ranked with it")
                             : (material ? "session too short to count, but other play data "
                                           "changed -- re-ranking recommendations"
                                         : "session too short to change recommendations");
                vlog::line(category, verdict);
            }
        }
        QMetaObject::invokeMethod(this, [this, syncOk, material, sessionTooShort, flags]() {
            // Only re-ranked when the data could have changed the model;
            // otherwise the list would be reshuffled by exploration alone,
            // which reads as the recommendations changing at random every time
            // a game is closed.
            if (!syncOk)
                setRecommendationStatus("Could not sync play data; recommendations may be stale");
            else if (material || (flags & SyncAlwaysRank))
                loadRecommendations();
            else if ((flags & SyncFromPlay) && sessionTooShort)
                setRecommendationStatus("Session too short to change recommendations");

            m_syncRunning = false;
            if (m_syncQueued >= 0) {
                const int next = m_syncQueued;
                const QSet<QString> judge = m_syncQueuedJudge;
                const QDateTime since = m_syncQueuedSince;
                m_syncQueued = -1;
                m_syncQueuedJudge.clear();
                m_syncQueuedSince = QDateTime();
                syncPlayData(next, judge, since);
            }
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
}

void VortexBridge::queueRecordedRefresh(const QStringList &keys, bool fromPlay) {
    if (m_recordedKeys.isEmpty())
        m_recordedSince = QDateTime::currentDateTime();
    for (QString key : keys) {
        // A PLAY started mid-scan reports the key it started with.
        for (int hop = 0; hop < 8 && m_keyMoves.contains(key); ++hop)
            key = m_keyMoves.value(key);
        m_recordedKeys.insert(key);
    }
    m_recordedByPlay = m_recordedByPlay || fromPlay;
    if (!m_recordedTimer) {
        m_recordedTimer = new QTimer(this);
        m_recordedTimer->setSingleShot(true);
        connect(m_recordedTimer, &QTimer::timeout, this, &VortexBridge::applyRecordedSessions);
    }
    if (!m_recordedTimer->isActive())
        m_recordedTimer->start(250);
}

void VortexBridge::applyRecordedSessions() {
    // A scan or a rename is still moving keys, and writes rows back by position.
    if (m_isLoading || m_renamesInFlight > 0) {
        m_recordedTimer->start(1000);
        return;
    }
    const QSet<QString> keys = m_recordedKeys;
    const bool fromPlay = m_recordedByPlay;
    // A session's end is stamped just before it is recorded and queued; the
    // margin covers that and a clock nudged meanwhile, nothing more, so an
    // older session of the same game is not judged in this one's place.
    const QDateTime since = m_recordedSince.addSecs(-120);
    m_recordedKeys.clear();
    m_recordedByPlay = false;

    loadUnassignedSessions();
    // No key: only a game to ask about. No library yet: the scan reads the file.
    if (keys.isEmpty() || m_internalGames.empty())
        return;
    refresh_steam_playtime();
    refreshPlayedRows(keys);
    syncPlayData(SyncSession | (fromPlay ? SyncFromPlay : 0), keys, since);
}

void VortexBridge::refreshPlayedRows(const QSet<QString> &keys) {
    QStringList changed;
    const int count = std::min(static_cast<int>(m_internalGames.size()),
                               static_cast<int>(m_gameList.size()));
    for (int i = 0; i < count; ++i) {
        const BridgeGame &bg = m_internalGames[i];
        if (!keys.isEmpty() && !keys.contains(QString::fromStdString(makePtKey(bg))))
            continue;
        m_gameList[i] = buildGameMap(bg);
        changed << QString::fromStdString(bg.installDir.string());
    }
    if (changed.isEmpty())
        return;
    invalidateGameIndex();
    syncPlayedLedger();
    scheduleArtNotify();
    for (const QString &installDir : changed)
        emit gameRowChanged(installDir);
}

void VortexBridge::setTrailersStartMuted(bool enabled) {
    if (enabled == m_trailersStartMuted)
        return;
    m_trailersStartMuted = enabled;
    saveSettings();
    emit trailersStartMutedChanged();
}

void VortexBridge::setTrailerQuality(int height) {
    height = std::clamp(height, 0, 4320);
    if (m_trailerServer)
        m_trailerServer->setQuality(height);
    if (height == m_trailerQuality)
        return;
    m_trailerQuality = height;
    saveSettings();
    emit trailerQualityChanged();
}

void VortexBridge::setCardScale(double scale) {
    scale = std::clamp(scale, 0.7, 1.2);
    if (qFuzzyCompare(scale, m_cardScale))
        return;
    m_cardScale = scale;
    saveSettings();
    emit cardScaleChanged();
}

void VortexBridge::setHideCardTitles(bool enabled) {
    if (enabled == m_hideCardTitles)
        return;
    m_hideCardTitles = enabled;
    saveSettings();
    emit hideCardTitlesChanged();
}

void VortexBridge::setSideMenuOpen(bool open) {
    if (open == m_sideMenuOpen)
        return;
    m_sideMenuOpen = open;
    saveSettings();
    emit sideMenuOpenChanged();
}

void VortexBridge::setClassicGamePage(bool classic) {
    if (classic == m_classicGamePage)
        return;
    m_classicGamePage = classic;
    saveSettings();
    emit classicGamePageChanged();
}

void VortexBridge::setBrowseRailFolded(const QString &rail, bool folded) {
    if (rail.isEmpty() || m_browseFoldedRails.contains(rail) == folded)
        return;
    if (folded)
        m_browseFoldedRails << rail;
    else
        m_browseFoldedRails.removeAll(rail);
    saveSettings();
    emit browseFoldedRailsChanged();
}

void VortexBridge::setBrowseHypedOnly(bool enabled) {
    if (enabled == m_browseHypedOnly)
        return;
    m_browseHypedOnly = enabled;
    saveSettings();
    emit browseHypedOnlyChanged();
    // Refetch every rail now rather than at the next visit an hour on. A
    // fetch still in flight was asked under the old filter; each load bumps
    // its rail's seq, which makes that reply stale.
    m_browseAnnouncedClock.invalidate();
    m_browseAnnouncedLoading = false;
    loadAnnounced();
    m_browseNewReleasesClock.invalidate();
    m_browseNewReleasesLoading = false;
    loadNewReleases();
    m_browseUpcomingClock.invalidate();
    m_browseUpcomingLoading = false;
    loadUpcoming();
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// The AI slop filter. Three signals hide a game (see analytics/ai_disclosure.py
// for what counts and what was measured): its Steam AI disclosure, its IGDB
// ai-generated keywords, and the user's own marks. recommend.py applies all
// three to Recommendations; Browse excludes the keywords in its IGDB queries,
// drops marks and known slop as rows arrive, and checks the rest's Steam pages
// in the background.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€

// IGDB keyword ids that mark a game -- ai_disclosure.SLOP_KEYWORDS. Change both
// together.
static constexpr const char *kAiSlopKeywordIds =
    "38148,40474,43816,44743,44208,46257,49229,36377,57350";

std::string VortexBridge::aiSlopWhere() const {
    // != (â€¦) is "has none of these" in IGDB's syntax, and keeps games with
    // no keywords at all (checked against /games/count, 2026-12-10).
    if (!m_aiSlopFilter)
        return std::string();
    const std::string none = std::string("keywords != (") + kAiSlopKeywordIds + ")";
    // Games the user unblocked come through anyway: IGDB takes a bracketed
    // "or" (checked 2026-12-11: ARC Raiders, excluded by its voices keyword,
    // counts again with "| id = (185258)").
    QStringList ids;
    for (const QVariant &value : m_aiSlopAllowed) {
        const qlonglong id = value.toMap().value("igdbId").toLongLong();
        if (id > 0)
            ids << QString::number(id);
    }
    if (ids.isEmpty())
        return " & " + none;
    return " & (" + none + " | id = (" + ids.join(',').toStdString() + "))";
}

bool VortexBridge::isAiSlopAllowed(int steamAppId, qlonglong igdbId) const {
    for (const QVariant &value : m_aiSlopAllowed) {
        const QVariantMap entry = value.toMap();
        if ((steamAppId > 0 && entry.value("steamAppId").toInt() == steamAppId)
            || (igdbId > 0 && entry.value("igdbId").toLongLong() == igdbId))
            return true;
    }
    return false;
}

QString VortexBridge::aiSlopAllowedJson() const {
    if (m_aiSlopAllowed.isEmpty())
        return QString();
    QJsonArray ids;
    for (const QVariant &value : m_aiSlopAllowed) {
        const QVariantMap entry = value.toMap();
        ids.append(QJsonObject{ { "steamAppId", entry.value("steamAppId").toInt() },
                                { "igdbId", entry.value("igdbId").toLongLong() } });
    }
    return QString::fromUtf8(QJsonDocument(ids).toJson(QJsonDocument::Compact));
}

QString VortexBridge::aiSlopMarksJson() const {
    if (m_aiSlopMarks.isEmpty())
        return QString();
    return QString::fromUtf8(QJsonDocument(QJsonArray::fromVariantList(m_aiSlopMarks))
                                 .toJson(QJsonDocument::Compact));
}

bool VortexBridge::isAiSlopMarked(qlonglong igdbId) const {
    if (igdbId <= 0)
        return false;
    for (const QVariant &mark : m_aiSlopMarks)
        if (mark.toMap().value("igdbId").toLongLong() == igdbId)
            return true;
    return false;
}

bool VortexBridge::dropAiSlop(QVariantList &rows) const {
    if (!m_aiSlopFilter)
        return false;
    const qsizetype before = rows.size();
    rows.erase(std::remove_if(rows.begin(), rows.end(), [this](const QVariant &value) {
        const QVariantMap row = value.toMap();
        const int steamAppId = row.value("steamAppId").toInt();
        const qlonglong igdbId = row.value("igdbId").toLongLong();
        return isAiSlopMarked(igdbId)
            || (m_aiSlopAppIds.contains(steamAppId) && !isAiSlopAllowed(steamAppId, igdbId));
    }), rows.end());
    return rows.size() != before;
}

// Found after a rail is up: out of the rails at once. BrowseRail sees a list
// that only lost cards and animates them out, so nothing is rebuilt. A held
// rail takes it on release. The search grid has no such animation and would
// jump back to the top, so it keeps the game until the next search.
void VortexBridge::dropAiSlopFromRails() {
    for (int list = 1; list <= 3; ++list)
        if (!m_aiSlopHeld.contains(list) && dropAiSlop(browseList(list)))
            emitBrowseList(list);
}

void VortexBridge::dropAiSlopFromBrowse() {
    if (dropAiSlop(m_browseResults))      emit browseResultsChanged();
    if (dropAiSlop(m_browseNewReleases))  emit browseNewReleasesChanged();
    if (dropAiSlop(m_browseUpcoming))     emit browseUpcomingChanged();
    if (dropAiSlop(m_browseAnnounced))    emit browseAnnouncedChanged();
}

// How long a fresh Browse list may wait for the cached half of its AI slop
// check. Python's start-up plus a cache read is about half a second.
static constexpr int kAiSlopHoldMs = 2500;

QVariantList &VortexBridge::browseList(int list) {
    switch (list) {
    case 1:  return m_browseNewReleases;
    case 2:  return m_browseUpcoming;
    case 3:  return m_browseAnnounced;
    default: return m_browseResults;
    }
}

void VortexBridge::emitBrowseList(int list) {
    switch (list) {
    case 1:  emit browseNewReleasesChanged(); break;
    case 2:  emit browseUpcomingChanged(); break;
    case 3:  emit browseAnnouncedChanged(); break;
    default: emit browseResultsChanged(); break;
    }
}

bool VortexBridge::holdForAiSlop(int list) {
    if (!m_aiSlopFilter)
        return false;
    QStringList ids;
    for (const QVariant &value : browseList(list)) {
        const int appId = value.toMap().value("steamAppId").toInt();
        if (appId > 0 && !m_aiSlopAppIds.contains(appId) && !m_aiCleanAppIds.contains(appId)
            && !m_aiSlopPending.contains(appId)) {
            m_aiSlopPending.insert(appId);
            ids << QString::number(appId);
        }
    }
    if (ids.isEmpty())
        return false;

    const std::optional<fs::path> script =
        existingPath(analyticsDir(m_baseDir) / "ai_disclosure.py");
    if (!script) {
        for (const QString &id : ids)
            m_aiSlopPending.remove(id.toInt());
        vlog::line("Browse", "AI slop check skipped: ai_disclosure.py not found");
        return false;
    }

    const int generation = ++m_aiSlopHoldGen[list];
    m_aiSlopHeld.insert(list);
    QTimer::singleShot(kAiSlopHoldMs, this, [this, list, generation]() {
        releaseAiSlopHold(list, generation);
    });

    const fs::path scriptPath = *script;
    QThread *thread = QThread::create([this, scriptPath, ids, list, generation]() {
        QString details;
        const bool ok = runPythonScriptStreaming(
            scriptPath, { "--check", ids.join(',') },
            [this, list, generation](const QString &line) {
                const QJsonObject answer = QJsonDocument::fromJson(line.toUtf8()).object();
                if (answer.value("cached").toBool()) {
                    // Every cached answer is in: show the list now.
                    QMetaObject::invokeMethod(this, [this, list, generation]() {
                        releaseAiSlopHold(list, generation);
                    }, Qt::QueuedConnection);
                    return;
                }
                const int appId = answer.value("appid").toInt();
                const QJsonValue slop = answer.value("slop");
                if (appId <= 0 || !slop.isBool())
                    return;
                const bool isSlop = slop.toBool();
                QMetaObject::invokeMethod(this, [this, appId, isSlop]() {
                    m_aiSlopPending.remove(appId);
                    (isSlop ? m_aiSlopAppIds : m_aiCleanAppIds).insert(appId);
                    if (isSlop)
                        dropAiSlopFromRails();
                }, Qt::QueuedConnection);
            },
            &details, 20 * 60 * 1000);
        QMetaObject::invokeMethod(this, [this, ids, ok, details, list, generation]() {
            // Ids never answered (unreadable pages, a failed run) may be asked
            // again next time.
            for (const QString &id : ids)
                m_aiSlopPending.remove(id.toInt());
            releaseAiSlopHold(list, generation);
            if (!ok)
                vlog::line("Browse", "AI slop check failed: " + details.toStdString());
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
    return true;
}

void VortexBridge::releaseAiSlopHold(int list, int generation) {
    // A later answer for the same list holds under a newer generation.
    if (!m_aiSlopHeld.contains(list) || m_aiSlopHoldGen.value(list) != generation)
        return;
    m_aiSlopHeld.remove(list);
    dropAiSlop(browseList(list));
    emitBrowseList(list);
}

void VortexBridge::refetchBrowse() {
    // As setBrowseHypedOnly(): each load bumps its rail's seq, so a reply
    // still in flight under the old filter is dropped.
    m_browseAnnouncedClock.invalidate();
    m_browseAnnouncedLoading = false;
    loadAnnounced();
    m_browseNewReleasesClock.invalidate();
    m_browseNewReleasesLoading = false;
    loadNewReleases();
    m_browseUpcomingClock.invalidate();
    m_browseUpcomingLoading = false;
    loadUpcoming();
    if (!m_browseQuery.isEmpty())
        searchCatalog(m_browseQuery);
}

void VortexBridge::setAiSlopFilter(bool enabled) {
    if (enabled == m_aiSlopFilter)
        return;
    m_aiSlopFilter = enabled;
    saveSettings();
    emit aiSlopFilterChanged();
    loadRecommendations();
    refetchBrowse();
}

void VortexBridge::markAiSlop(qlonglong igdbId, const QString &name) {
    const QString trimmed = name.trimmed();
    if ((igdbId <= 0 && trimmed.isEmpty()) || isAiSlopMarked(igdbId))
        return;
    m_aiSlopMarks << QVariantMap{ { "igdbId", igdbId }, { "name", trimmed } };
    // Marked after being unblocked: the mark is the newer word.
    const qsizetype allowedBefore = m_aiSlopAllowed.size();
    m_aiSlopAllowed.erase(std::remove_if(m_aiSlopAllowed.begin(), m_aiSlopAllowed.end(),
        [igdbId](const QVariant &value) {
            return igdbId > 0 && value.toMap().value("igdbId").toLongLong() == igdbId;
        }), m_aiSlopAllowed.end());
    saveSettings();
    emit aiSlopMarksChanged();
    if (m_aiSlopAllowed.size() != allowedBefore)
        emit aiSlopAllowedChanged();
    vlog::line("Browse", "Marked as AI slop: " + trimmed.toStdString());
    dropAiSlopFromBrowse();
    loadRecommendations();
}

void VortexBridge::unmarkAiSlop(qlonglong igdbId) {
    const qsizetype before = m_aiSlopMarks.size();
    m_aiSlopMarks.erase(std::remove_if(m_aiSlopMarks.begin(), m_aiSlopMarks.end(),
        [igdbId](const QVariant &mark) {
            return mark.toMap().value("igdbId").toLongLong() == igdbId;
        }), m_aiSlopMarks.end());
    if (m_aiSlopMarks.size() == before)
        return;
    saveSettings();
    emit aiSlopMarksChanged();
    loadRecommendations();
    // The rows were dropped, not hidden; only a refetch brings the game back.
    refetchBrowse();
}

qlonglong VortexBridge::igdbIdFor(const QString &name) const {
    const std::string wanted = make_canonical(name.toStdString());
    if (wanted.empty())
        return 0;
    for (const BridgeGame &bg : m_internalGames) {
        if (bg.igdb_id > 0 && make_canonical(bg.name) == wanted)
            return bg.igdb_id;
    }
    return igdb_cached_id_for(name.toStdString());
}

// A mark by id, or by name for one made where no id was known.
static bool aiSlopMarkMatches(const QVariantMap &mark, qlonglong igdbId,
                              const std::string &canonicalName) {
    if (igdbId > 0 && mark.value("igdbId").toLongLong() == igdbId)
        return true;
    return !canonicalName.empty()
        && make_canonical(mark.value("name").toString().toStdString()) == canonicalName;
}

bool VortexBridge::isAiSlopMarkedFor(qlonglong igdbId, const QString &name) const {
    const std::string canonical = make_canonical(name.toStdString());
    for (const QVariant &mark : m_aiSlopMarks)
        if (aiSlopMarkMatches(mark.toMap(), igdbId, canonical))
            return true;
    return false;
}

void VortexBridge::unmarkAiSlopFor(qlonglong igdbId, const QString &name) {
    const std::string canonical = make_canonical(name.toStdString());
    const qsizetype before = m_aiSlopMarks.size();
    m_aiSlopMarks.erase(std::remove_if(m_aiSlopMarks.begin(), m_aiSlopMarks.end(),
        [igdbId, &canonical](const QVariant &mark) {
            return aiSlopMarkMatches(mark.toMap(), igdbId, canonical);
        }), m_aiSlopMarks.end());
    if (m_aiSlopMarks.size() == before)
        return;
    saveSettings();
    emit aiSlopMarksChanged();
    vlog::line("Browse", "Unmarked as AI slop: " + name.trimmed().toStdString());
    loadRecommendations();
    refetchBrowse();
}

// â”€â”€ The blocked-games list (Settings â†’ Recommendations â†’ Hide AI slop) â”€â”€â”€â”€â”€

void VortexBridge::scheduleAiSlopRefresh() {
    const int generation = ++m_aiSlopRefreshGen;
    QTimer::singleShot(1200, this, [this, generation]() {
        if (generation != m_aiSlopRefreshGen)
            return;
        loadRecommendations();
        // Rows were dropped, not hidden; only a refetch brings games back.
        refetchBrowse();
    });
}

void VortexBridge::loadAiSlopBlocked() {
    const std::optional<fs::path> script =
        existingPath(analyticsDir(m_baseDir) / "ai_disclosure.py");
    if (!script) {
        vlog::line("Settings", "AI slop list unavailable: ai_disclosure.py not found");
        return;
    }
    const int generation = ++m_aiSlopBlockedGen;
    // Its own signal: the list itself has not changed, and is long to pass on.
    m_aiSlopBlockedLoading = true;
    emit aiSlopBlockedLoadingChanged();

    const fs::path scriptPath = *script;
    QThread *thread = QThread::create([this, scriptPath, generation]() {
        QVariantList games;
        QString details;
        const bool ok = runPythonScriptStreaming(
            scriptPath, { "--list" },
            [&games](const QString &line) {
                const QJsonObject game = QJsonDocument::fromJson(line.toUtf8()).object();
                if (!game.isEmpty())
                    games << game.toVariantMap();
            },
            &details, 3 * 60 * 1000);
        QMetaObject::invokeMethod(this, [this, games, ok, details, generation]() {
            if (generation != m_aiSlopBlockedGen)
                return;
            if (!ok)
                vlog::line("Settings", "AI slop list failed: " + details.toStdString());

            // What Steam or IGDB flag, less what the user unblocked, plus
            // what the user marked -- which is what the filter hides.
            QVariantList blocked;
            QSet<qlonglong> listed;
            for (const QVariant &value : games) {
                QVariantMap game = value.toMap();
                const int steamAppId = game.value("steamAppId").toInt();
                const qlonglong igdbId = game.value("igdbId").toLongLong();
                const bool marked = isAiSlopMarked(igdbId);
                if (!marked && isAiSlopAllowed(steamAppId, igdbId))
                    continue;
                QStringList why;
                const QStringList steam = game.value("steam").toStringList();
                if (!steam.isEmpty())
                    why << "Steam disclosure: " + steam.join(", ");
                QStringList igdb;
                for (const QString &keyword : game.value("igdb").toStringList())
                    igdb << QString(keyword).remove("ai-generated ").trimmed();
                if (!igdb.isEmpty())
                    why << "IGDB: AI " + igdb.join(", ");
                if (marked)
                    why.prepend("Marked by you");
                game["why"] = why.join("  Â·  ");
                game["marked"] = marked;
                game["flagged"] = true;
                blocked << game;
                if (igdbId > 0)
                    listed.insert(igdbId);
            }
            // Marks for games neither source flags, first: the user's own.
            QVariantList marks;
            for (const QVariant &value : m_aiSlopMarks) {
                const QVariantMap mark = value.toMap();
                const qlonglong igdbId = mark.value("igdbId").toLongLong();
                if (igdbId > 0 && listed.contains(igdbId))
                    continue;
                marks << QVariantMap{ { "steamAppId", 0 }, { "igdbId", igdbId },
                                      { "name", mark.value("name") }, { "owned", false },
                                      { "why", "Marked by you" }, { "marked", true },
                                      { "flagged", false } };
            }
            m_aiSlopBlocked = marks + blocked;
            m_aiSlopBlockedLoading = false;
            emit aiSlopBlockedLoadingChanged();
            emit aiSlopBlockedChanged();
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
}

void VortexBridge::unblockAiSlop(const QVariantMap &game) {
    const int steamAppId = game.value("steamAppId").toInt();
    const qlonglong igdbId = game.value("igdbId").toLongLong();
    const QString name = game.value("name").toString();

    if (isAiSlopMarked(igdbId)) {
        m_aiSlopMarks.erase(std::remove_if(m_aiSlopMarks.begin(), m_aiSlopMarks.end(),
            [igdbId](const QVariant &mark) {
                return mark.toMap().value("igdbId").toLongLong() == igdbId;
            }), m_aiSlopMarks.end());
        emit aiSlopMarksChanged();
    }
    if (game.value("flagged").toBool() && !isAiSlopAllowed(steamAppId, igdbId)) {
        QString why = game.value("why").toString();
        why.remove(QStringLiteral("Marked by you  Â·  "));
        m_aiSlopAllowed << QVariantMap{ { "steamAppId", steamAppId }, { "igdbId", igdbId },
                                        { "name", name }, { "why", why } };
        emit aiSlopAllowedChanged();
    }
    saveSettings();

    const qsizetype before = m_aiSlopBlocked.size();
    m_aiSlopBlocked.erase(std::remove_if(m_aiSlopBlocked.begin(), m_aiSlopBlocked.end(),
        [steamAppId, igdbId, &name](const QVariant &value) {
            const QVariantMap row = value.toMap();
            return row.value("steamAppId").toInt() == steamAppId
                && row.value("igdbId").toLongLong() == igdbId
                && row.value("name").toString() == name;
        }), m_aiSlopBlocked.end());
    if (m_aiSlopBlocked.size() != before)
        emit aiSlopBlockedChanged();

    vlog::line("Settings", "Unblocked from the AI slop filter: " + name.toStdString());
    scheduleAiSlopRefresh();
}

void VortexBridge::reblockAiSlop(const QVariantMap &entry) {
    const int steamAppId = entry.value("steamAppId").toInt();
    const qlonglong igdbId = entry.value("igdbId").toLongLong();
    const qsizetype before = m_aiSlopAllowed.size();
    m_aiSlopAllowed.erase(std::remove_if(m_aiSlopAllowed.begin(), m_aiSlopAllowed.end(),
        [steamAppId, igdbId](const QVariant &value) {
            const QVariantMap row = value.toMap();
            return row.value("steamAppId").toInt() == steamAppId
                && row.value("igdbId").toLongLong() == igdbId;
        }), m_aiSlopAllowed.end());
    if (m_aiSlopAllowed.size() == before)
        return;
    saveSettings();
    emit aiSlopAllowedChanged();
    vlog::line("Settings", "Blocked again by the AI slop filter: "
                           + entry.value("name").toString().toStdString());
    // Back on the blocked list, in its place there.
    loadAiSlopBlocked();
    // Browse rows already showing it are dropped now; the rest on refresh.
    dropAiSlopFromBrowse();
    scheduleAiSlopRefresh();
}

// A row taken off the wishlist keeps its "wishlisted" flag at false rather than
// leaving m_wishlist. Absent means true: every entry written before the flag
// existed was, by definition, on the list.
static bool isWishlistedRow(const QVariantMap &entry) {
    return entry.value("wishlisted", true).toBool();
}

QVariantList VortexBridge::wishlistGames() const {
    QVariantList list;
    for (const QVariant &entry : m_wishlist) {
        if (isWishlistedRow(entry.toMap()))
            list << entry;
    }
    return list;
}

bool VortexBridge::isWishlisted(QString name) const {
    for (const QVariant &entry : m_wishlist) {
        const QVariantMap row = entry.toMap();
        if (QString::compare(row.value("name").toString(), name,
                             Qt::CaseInsensitive) == 0)
            return isWishlistedRow(row);
    }
    return false;
}

bool VortexBridge::toggleWishlist(QString name) {
    // Flagged rather than removed. wishlistGames() already hides an unflagged
    // row, so dropping it bought nothing and cost the only copy of the game's
    // art and metadata -- removing an entry and adding it straight back rebuilt
    // it from the recommendations, and for a game those have since moved past,
    // that meant a blank page under the user without the panel ever closing.
    // Added to and never pruned, like the favourite snapshots.
    for (int i = 0; i < m_wishlist.size(); ++i) {
        QVariantMap entry = m_wishlist[i].toMap();
        if (QString::compare(entry.value("name").toString(), name,
                             Qt::CaseInsensitive) != 0)
            continue;

        const bool saved = !isWishlistedRow(entry);
        entry["wishlisted"] = saved;
        if (saved)   // re-added: the list reads as when you saved it, not first saved it
            entry["addedAt"] = QDateTime::currentDateTime().toString(Qt::ISODate);
        m_wishlist[i] = entry;
        saveWishlist();
        emit wishlistChanged();
        return saved;
    }

    // Snapshot the metadata: wishlist entries are unowned, so they are absent
    // from gameList and there would be nothing to render them from later. It
    // also keeps the tab working with Postgres stopped and no network.
    // Same order updateFavoriteSnapshot() builds from, and for the same reason:
    // a game can be saved from any tab, and only the list it is showing in has
    // a row to copy.
    QVariantMap snapshot = findGameByName(m_recommendationList, name);
    if (snapshot.isEmpty())
        snapshot = findGameByName(m_favoriteSnapshots, name);
    if (snapshot.isEmpty())
        snapshot = findGameByName(playedGames(), name);
    if (snapshot.isEmpty())
        snapshot = findGameByName(m_browseSnapshots, name);
    if (snapshot.isEmpty())
        snapshot = bareSnapshotFor(name);

    snapshot.remove("score");
    snapshot.remove("reason");
    snapshot.remove("inspiredBy");
    snapshot.remove("section");
    snapshot.remove("similarity");
    snapshot.remove("installed");   // a played row's momentary install state
    snapshot["wishlisted"] = true;
    snapshot["addedAt"] = QDateTime::currentDateTime().toString(Qt::ISODate);
    bindArtworkFromCache(m_baseDir, name, snapshot);
    prepareLiveArtwork(snapshot);

    m_wishlist << snapshot;
    saveWishlist();
    emit wishlistChanged();
    // Deliberately no loadRecommendations() here: the wishlist is a saved list
    // and has no influence on ranking, so there is nothing to recompute.
    return true;
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// Browse â€” free search over the whole IGDB catalog
//
// IGDB is queried through igdb_query(), which is blocking WinHTTP like every
// other IGDB call here, so each request runs on its own thread and hands the
// raw JSON back to the main thread to parse. Steam's reviews need no key and
// go through m_network like the cover downloads do.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
static QString igdbImageUrl(const QString &imageId, const char *size) {
    if (imageId.isEmpty())
        return {};
    return QStringLiteral("https://images.igdb.com/igdb/image/upload/t_%1/%2.jpg")
               .arg(QLatin1String(size), imageId);
}

// Apicalypse strings are double-quoted; the query is whatever the user typed.
std::string apicalypseQuoted(const QString &text) {
    std::string out;
    for (const char c : text.toStdString()) {
        if (c == '"' || c == '\\')
            out.push_back('\\');
        out.push_back(c);
    }
    return out;
}

static QStringList igdbNames(const QJsonValue &value) {
    QStringList names;
    for (const QJsonValue &entry : value.toArray()) {
        const QString name = entry.toObject().value("name").toString();
        if (!name.isEmpty())
            names << name;
    }
    return names;
}

// involved_companies is one list with a developer/publisher flag on each
// entry; `role` picks which of the two to collect.
static QStringList igdbCompanies(const QJsonValue &value, const char *role) {
    QStringList names;
    for (const QJsonValue &entry : value.toArray()) {
        const QJsonObject company = entry.toObject();
        if (!company.value(QLatin1String(role)).toBool())
            continue;
        const QString name = company.value("company").toObject().value("name").toString();
        if (!name.isEmpty() && !names.contains(name))
            names << name;
    }
    return names;
}

static QString hoursLabel(qlonglong seconds) {
    if (seconds <= 0)
        return {};
    const qlonglong hours = (seconds + 1800) / 3600;
    return hours > 0 ? QString::number(hours) + " Hours" : QStringLiteral("< 1 Hour");
}

// Steam is external_game_source 1 -- the same mapping igdb_resolve_game()
// uses for its appid lookup.
static int igdbSteamAppId(const QJsonObject &game) {
    for (const QJsonValue &entry : game.value("external_games").toArray()) {
        const QJsonObject ext = entry.toObject();
        if (ext.value("external_game_source").toInt() != 1)
            continue;
        const int appId = ext.value("uid").toString().toInt();
        if (appId > 0)
            return appId;
    }
    return 0;
}

// One grid card per game in an IGDB /games answer. Search results and new
// releases share this shape, so either can open BrowseDetails.
static QVariantList browseRows(const QByteArray &json, const QVariantList &library) {
    QVariantList rows;
    for (const QJsonValue &value : QJsonDocument::fromJson(json).array()) {
        const QJsonObject game = value.toObject();
        const QString name = game.value("name").toString();
        if (name.isEmpty())
            continue;

        QVariantMap row;
        row["igdbId"]   = game.value("id").toVariant().toLongLong();
        row["name"]     = name;
        row["coverUrl"] = igdbImageUrl(
            game.value("cover").toObject().value("image_id").toString(), "cover_big");
        const qlonglong released = game.value("first_release_date").toVariant().toLongLong();
        const QDate date = released > 0
            ? QDateTime::fromSecsSinceEpoch(released).date() : QDate();
        row["year"]        = date.isValid() ? QString::number(date.year()) : QString();
        row["releaseDate"] = date.isValid() ? date.toString("d MMM yyyy") : QString();
        row["developer"] = igdbCompanies(game.value("involved_companies"), "developer")
                               .value(0);
        row["genres"]    = igdbNames(game.value("genres")).join(", ");
        row["rating"]    = game.value("total_rating").toDouble(0.0);
        row["owned"]     = !findGameByName(library, name).isEmpty();
        // For the AI slop filter's Steam check (ai_disclosure.py --check).
        row["steamAppId"] = igdbSteamAppId(game);
        rows << row;
    }
    return rows;
}

// What to tell the user when an igdb_query() for the grid throws.
static QString browseErrorMessage(const QString &error) {
    if (error.contains("credentials are not set"))
        return QStringLiteral("Browse needs IGDB keys. Add them in Settings.");
    if (error.contains("authentication"))
        return QStringLiteral("IGDB refused the saved keys. Check them in Settings.");
    return QStringLiteral("Could not reach IGDB. Check your connection.");
}

// The typed text in the shape of an IGDB slug: "Majora's Mask" ->
// "majoras-mask", "PokÃ©mon" -> "pokemon". Empty when nothing alphanumeric
// is left.
QString igdbSlug(const QString &text) {
    QString slug;
    for (const QChar c : text.normalized(QString::NormalizationForm_D).toLower()) {
        if (c.category() == QChar::Mark_NonSpacing || c == '\'' || c == QChar(0x2019))
            continue;
        if (c.isLetterOrNumber() && c.unicode() < 0x80)
            slug += c;
        else if (!slug.isEmpty() && !slug.endsWith('-'))
            slug += '-';
    }
    while (slug.endsWith('-'))
        slug.chop(1);
    return slug;
}

void VortexBridge::searchCatalog(QString query) {
    query = query.trimmed();
    if (query.isEmpty()) {
        clearBrowse();
        return;
    }
    const int seq = ++m_browseSearchSeq;
    m_browseQuery = query;
    m_aiSlopHeld.remove(0);         // an older answer still waiting is stale

    m_browseSearching = true;
    m_browseStatus.clear();
    emit browseResultsChanged();

    // IGDB's `search` only matches whole words, so "zeld" or "hal" finds
    // nothing. Names that start with the text come first, then names that
    // contain it anywhere, most-rated first; the word search only tops the
    // list up. Name matching is accent-sensitive ("pokemon" misses "PokÃ©mon"),
    // so each test also tries the slug, which IGDB keeps in plain ASCII.
    const std::string quoted = apicalypseQuoted(query);
    const std::string slug = apicalypseQuoted(igdbSlug(query));
    auto nameTest = [&](const char *open, const char *close) {
        std::string test = "name ~ " + std::string(open) + "\"" + quoted + "\"" + close;
        if (!slug.empty())
            test = "(" + test + " | slug ~ " + open + "\"" + slug + "\"" + close + ")";
        return test;
    };
    // The AI slop filter's IGDB half: games tagged ai-generated never come
    // back at all. Their Steam half is checked after the rows arrive.
    const std::string slop = aiSlopWhere();
    const std::string fields =
        "fields id,name,cover.image_id,first_release_date,total_rating,"
        "genres.name,involved_companies.company.name,involved_companies.developer,"
        "external_games.uid,external_games.external_game_source; ";
    // `search` cannot go in a multiquery: IGDB answers the whole request
    // with an empty list if any part of it uses one.
    const std::string matchBody =
        "query games \"prefix\" { " + fields +
        "where " + nameTest("", "*") + " & version_parent = null" + slop + "; "
        "sort total_rating_count desc; limit 50; };"
        "query games \"contains\" { " + fields +
        "where " + nameTest("*", "*") + " & version_parent = null" + slop + "; "
        "sort total_rating_count desc; limit 50; };";
    // IGDB answers a `search` with HTTP 500 when its where clause has any "|"
    // (checked 2026-12-11: even "(version_parent = null | id = 1)" fails), and
    // aiSlopWhere() adds one as soon as the user unblocks a game. So the word
    // search asks for keywords instead and the slop filter runs here.
    const std::string searchBody =
        "search \"" + quoted + "\"; " + fields.substr(0, fields.size() - 2) +
        ",keywords; where version_parent = null; limit 50;";
    QSet<qlonglong> slopKeywords;
    QSet<qlonglong> slopAllowed;
    if (m_aiSlopFilter) {
        for (const QString &id : QString::fromLatin1(kAiSlopKeywordIds).split(','))
            slopKeywords.insert(id.trimmed().toLongLong());
        for (const QVariant &value : m_aiSlopAllowed) {
            const qlonglong id = value.toMap().value("igdbId").toLongLong();
            if (id > 0)
                slopAllowed.insert(id);
        }
    }

    QThread *thread = QThread::create([this, seq, matchBody, searchBody,
                                       slopKeywords, slopAllowed]() {
        QByteArray json;
        QString error;
        try {
            // One /games-shaped array, in order and without repeats, for
            // browseRows().
            QJsonArray games;
            QSet<qlonglong> seen;
            auto add = [&](const QJsonArray &found) {
                for (const QJsonValue &game : found) {
                    const qlonglong id = game.toObject().value("id").toVariant().toLongLong();
                    if (games.size() < 50 && !seen.contains(id)) {
                        seen.insert(id);
                        games.append(game);
                    }
                }
            };
            const QJsonArray answers = QJsonDocument::fromJson(
                QByteArray::fromStdString(igdb_query("multiquery", matchBody))).array();
            for (const char *name : {"prefix", "contains"}) {
                for (const QJsonValue &answer : answers) {
                    if (answer.toObject().value("name").toString() == QLatin1String(name))
                        add(answer.toObject().value("result").toArray());
                }
            }
            if (games.size() < 50) {
                // Only a top-up: if it fails, the name matches above still
                // stand, and only an empty list reports the error.
                try {
                    QJsonArray kept;
                    const QJsonArray found = QJsonDocument::fromJson(QByteArray::fromStdString(
                        igdb_query("games", searchBody))).array();
                    for (const QJsonValue &value : found) {
                        QJsonObject game = value.toObject();
                        const qlonglong id = game.value("id").toVariant().toLongLong();
                        bool slop = false;
                        if (!slopAllowed.contains(id)) {
                            for (const QJsonValue &kw : game.value("keywords").toArray())
                                slop = slop || slopKeywords.contains(kw.toVariant().toLongLong());
                        }
                        if (slop)
                            continue;
                        game.remove("keywords");
                        kept.append(game);
                    }
                    add(kept);
                } catch (const std::exception &e) {
                    if (games.isEmpty())
                        throw;
                    vlog::line("Browse", std::string("Word search top-up failed: ") + e.what());
                }
            }
            json = QJsonDocument(games).toJson(QJsonDocument::Compact);
        } catch (const std::exception &e) {
            error = QString::fromStdString(e.what());
        }
        QMetaObject::invokeMethod(this, [this, seq, json, error]() {
            applyBrowseResults(seq, json, error);
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
}

void VortexBridge::clearBrowse() {
    ++m_browseSearchSeq;            // anything still in flight is now stale
    m_browseQuery.clear();
    m_aiSlopHeld.remove(0);
    m_browseResults.clear();
    m_browseSearching = false;
    m_browseStatus.clear();
    emit browseResultsChanged();
}

void VortexBridge::applyBrowseResults(int seq, const QByteArray &json,
                                      const QString &error) {
    if (seq != m_browseSearchSeq)
        return;                     // superseded by a later keystroke

    m_browseSearching = false;
    m_browseResults.clear();

    if (!error.isEmpty()) {
        vlog::line("Browse", "Search failed: " + error.toStdString());
        m_browseStatus = browseErrorMessage(error);
        emit browseResultsChanged();
        return;
    }

    m_browseResults = browseRows(json, m_gameList);
    dropAiSlop(m_browseResults);
    m_browseStatus = m_browseResults.isEmpty()
        ? QStringLiteral("No games found.") : QString();
    if (!holdForAiSlop(0))
        emit browseResultsChanged();
}

// Recent enough to count as new, and how many IGDB follows a game needs to
// make the list while Settings' hype switch is on. Without the floor the
// window is mostly untracked shovelware released the same week.
static constexpr qint64 kNewReleaseWindowDays = 45;
static constexpr int    kNewReleaseMinHypes   = 3;
// The most games one rail asks IGDB for (IGDB allows 500 a request). Enough
// for every hyped game in each window as measured on 2026-12-08 -- 125 new
// releases, 158 upcoming, 30 newly announced -- with room to spare; only
// with the hype switch off does a rail still stop short. The list builds its
// cards as they scroll into view, so a long rail costs little.
static constexpr int    kBrowseRailLimit      = 200;
// A good list is reused for this long before the next visit refetches it.
static constexpr qint64 kNewReleaseRefreshMs  = 60LL * 60 * 1000;

void VortexBridge::loadNewReleases() {
    if (m_browseNewReleasesLoading)
        return;
    if (m_browseNewReleasesClock.isValid()
        && m_browseNewReleasesClock.elapsed() < kNewReleaseRefreshMs) {
        // A revisit: the tab replays its pop-in anyway, so this is when the
        // AI slop found since the rail was shown can leave it unnoticed.
        if (!m_aiSlopHeld.contains(1) && dropAiSlop(browseList(1)))
            emit browseNewReleasesChanged();
        return;
    }
    const int seq = ++m_browseNewReleasesSeq;

    m_browseNewReleasesLoading = true;
    m_browseNewReleasesStatus.clear();
    emit browseNewReleasesChanged();

    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const qint64 since = now - kNewReleaseWindowDays * 24 * 60 * 60;
    const std::string hypes = m_browseHypedOnly
        ? " & hypes >= " + std::to_string(kNewReleaseMinHypes) : std::string();
    // game_type = 0 is "main game"; see igdb_catalog.py on why not `category`.
    const std::string body =
        "fields id,name,cover.image_id,first_release_date,total_rating,"
        "genres.name,involved_companies.company.name,involved_companies.developer,"
        "external_games.uid,external_games.external_game_source; "
        "where first_release_date <= " + std::to_string(now) +
        " & first_release_date >= " + std::to_string(since) +
        " & game_type = 0 & version_parent = null & cover != null" + hypes + aiSlopWhere() + "; "
        "sort first_release_date desc; limit " + std::to_string(kBrowseRailLimit) + ";";

    QThread *thread = QThread::create([this, seq, body]() {
        QByteArray json;
        QString error;
        try {
            json = QByteArray::fromStdString(igdb_query("games", body));
        } catch (const std::exception &e) {
            error = QString::fromStdString(e.what());
        }
        QMetaObject::invokeMethod(this, [this, seq, json, error]() {
            applyNewReleases(seq, json, error);
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
}

void VortexBridge::applyNewReleases(int seq, const QByteArray &json, const QString &error) {
    if (seq != m_browseNewReleasesSeq)
        return;                     // asked before the hype filter changed
    m_browseNewReleasesLoading = false;

    if (!error.isEmpty()) {
        // The clock is left alone, so the next visit to the tab retries.
        vlog::line("Browse", "New releases failed: " + error.toStdString());
        m_browseNewReleasesStatus = browseErrorMessage(error);
        emit browseNewReleasesChanged();
        return;
    }

    m_browseNewReleases = browseRows(json, m_gameList);
    dropAiSlop(m_browseNewReleases);
    m_browseNewReleasesStatus = m_browseNewReleases.isEmpty()
        ? QStringLiteral("No new releases found.") : QString();
    m_browseNewReleasesClock.start();
    if (!holdForAiSlop(1))
        emit browseNewReleasesChanged();
}

// Unreleased games run far thinner than recent ones -- most are placeholder
// listings nobody follows -- so the Upcoming rail asks for more interest.
static constexpr int    kUpcomingMinHypes     = 10;

void VortexBridge::loadUpcoming() {
    if (m_browseUpcomingLoading)
        return;
    if (m_browseUpcomingClock.isValid()
        && m_browseUpcomingClock.elapsed() < kNewReleaseRefreshMs) {
        // A revisit: the tab replays its pop-in anyway, so this is when the
        // AI slop found since the rail was shown can leave it unnoticed.
        if (!m_aiSlopHeld.contains(2) && dropAiSlop(browseList(2)))
            emit browseUpcomingChanged();
        return;
    }
    const int seq = ++m_browseUpcomingSeq;

    m_browseUpcomingLoading = true;
    m_browseUpcomingStatus.clear();
    emit browseUpcomingChanged();

    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const std::string hypes = m_browseHypedOnly
        ? " & hypes >= " + std::to_string(kUpcomingMinHypes) : std::string();
    const std::string body =
        "fields id,name,cover.image_id,first_release_date,total_rating,"
        "genres.name,involved_companies.company.name,involved_companies.developer,"
        "external_games.uid,external_games.external_game_source; "
        "where first_release_date > " + std::to_string(now) +
        " & game_type = 0 & version_parent = null & cover != null" + hypes + aiSlopWhere() + "; "
        "sort first_release_date asc; limit " + std::to_string(kBrowseRailLimit) + ";";

    QThread *thread = QThread::create([this, seq, body]() {
        QByteArray json;
        QString error;
        try {
            json = QByteArray::fromStdString(igdb_query("games", body));
        } catch (const std::exception &e) {
            error = QString::fromStdString(e.what());
        }
        QMetaObject::invokeMethod(this, [this, seq, json, error]() {
            applyUpcoming(seq, json, error);
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
}

void VortexBridge::applyUpcoming(int seq, const QByteArray &json, const QString &error) {
    if (seq != m_browseUpcomingSeq)
        return;                     // asked before the hype filter changed
    m_browseUpcomingLoading = false;

    if (!error.isEmpty()) {
        // The clock is left alone, so the next visit to the tab retries.
        vlog::line("Browse", "Upcoming failed: " + error.toStdString());
        m_browseUpcomingStatus = browseErrorMessage(error);
        emit browseUpcomingChanged();
        return;
    }

    m_browseUpcoming = browseRows(json, m_gameList);
    dropAiSlop(m_browseUpcoming);
    m_browseUpcomingStatus = m_browseUpcoming.isEmpty()
        ? QStringLiteral("No upcoming games found.") : QString();
    m_browseUpcomingClock.start();
    if (!holdForAiSlop(2))
        emit browseUpcomingChanged();
}

// IGDB keeps no announce date, but its editors add a game when it is
// revealed, so an unreleased game whose entry is recent was most likely just
// announced. A fresh entry has had little time to gather follows, so the
// floor sits lower than the other rails'; it still drops placeholder listings.
// Like theirs, it applies only while Settings' hype switch is on.
static constexpr qint64 kAnnouncedWindowDays = 30;
static constexpr int    kAnnouncedMinHypes   = 2;

void VortexBridge::loadAnnounced() {
    if (m_browseAnnouncedLoading)
        return;
    if (m_browseAnnouncedClock.isValid()
        && m_browseAnnouncedClock.elapsed() < kNewReleaseRefreshMs) {
        // A revisit: the tab replays its pop-in anyway, so this is when the
        // AI slop found since the rail was shown can leave it unnoticed.
        if (!m_aiSlopHeld.contains(3) && dropAiSlop(browseList(3)))
            emit browseAnnouncedChanged();
        return;
    }
    const int seq = ++m_browseAnnouncedSeq;

    m_browseAnnouncedLoading = true;
    m_browseAnnouncedStatus.clear();
    emit browseAnnouncedChanged();

    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const qint64 since = now - kAnnouncedWindowDays * 24 * 60 * 60;
    const std::string hypes = m_browseHypedOnly
        ? " & hypes >= " + std::to_string(kAnnouncedMinHypes) : std::string();
    // Unreleased means a future date or none yet (TBA).
    const std::string body =
        "fields id,name,cover.image_id,first_release_date,total_rating,"
        "genres.name,involved_companies.company.name,involved_companies.developer,"
        "external_games.uid,external_games.external_game_source; "
        "where created_at >= " + std::to_string(since) +
        " & (first_release_date > " + std::to_string(now) + " | first_release_date = null)"
        " & game_type = 0 & version_parent = null & cover != null" + hypes + aiSlopWhere() + "; "
        "sort created_at desc; limit " + std::to_string(kBrowseRailLimit) + ";";

    QThread *thread = QThread::create([this, seq, body]() {
        QByteArray json;
        QString error;
        try {
            json = QByteArray::fromStdString(igdb_query("games", body));
        } catch (const std::exception &e) {
            error = QString::fromStdString(e.what());
        }
        QMetaObject::invokeMethod(this, [this, seq, json, error]() {
            applyAnnounced(seq, json, error);
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
}

void VortexBridge::applyAnnounced(int seq, const QByteArray &json, const QString &error) {
    if (seq != m_browseAnnouncedSeq)
        return;                     // asked before the hype filter changed
    m_browseAnnouncedLoading = false;

    if (!error.isEmpty()) {
        // The clock is left alone, so the next visit to the tab retries.
        vlog::line("Browse", "Newly announced failed: " + error.toStdString());
        m_browseAnnouncedStatus = browseErrorMessage(error);
        emit browseAnnouncedChanged();
        return;
    }

    m_browseAnnounced = browseRows(json, m_gameList);
    dropAiSlop(m_browseAnnounced);
    m_browseAnnouncedStatus = m_browseAnnounced.isEmpty()
        ? QStringLiteral("No newly announced games found.") : QString();
    m_browseAnnouncedClock.start();
    if (!holdForAiSlop(3))
        emit browseAnnouncedChanged();
}

void VortexBridge::loadBrowseDetails(qlonglong igdbId) {
    if (igdbId <= 0)
        return;
    const int seq = ++m_browseDetailsSeq;

    // The grid row stands in until the full answer lands, so the page opens
    // on a title and a cover rather than on nothing.
    QVariantMap seed;
    for (const QVariantList *list : {&m_browseResults, &m_browseNewReleases, &m_browseUpcoming,
                                     &m_browseAnnounced}) {
        for (const QVariant &entry : *list) {
            const QVariantMap row = entry.toMap();
            if (row.value("igdbId").toLongLong() == igdbId) {
                seed = row;
                break;
            }
        }
        if (!seed.isEmpty())
            break;
    }
    // The grid row carries genres pre-joined; the page reads them as a list.
    if (seed.value("genres").typeId() == QMetaType::QString) {
        QStringList genres;
        for (const QString &genre : seed.value("genres").toString().split(',', Qt::SkipEmptyParts))
            genres << genre.trimmed();
        seed["genres"] = genres;
    }
    seed["igdbId"] = igdbId;

    // The banner and logo need only the name, which the grid row already
    // has, so their lookup starts now rather than once IGDB has answered: a
    // cached answer goes straight up, and SteamGridDB runs alongside IGDB.
    // Only Steam's CDN, the fallback, waits for IGDB's Steam app id.
    const QString name = seed.value("name").toString();
    const bool owned = !name.isEmpty() && !findGameByName(m_gameList, name).isEmpty();
    // The grid row's coverUrl is IGDB's: held back like every other unowned
    // cover until SteamGridDB has answered without one. An owned game's page
    // keeps IGDB's cover as before.
    if (!name.isEmpty() && !owned) {
        const auto cached = m_liveArtCache.constFind(liveArtKey(name));
        if (cached != m_liveArtCache.constEnd()) {
            seed["bannerUrl"] = cached.value().value("liveHeroUrl").toString();
            seed["logoUrl"]   = cached.value().value("liveLogoUrl").toString();
        }
        setBrowseCover(seed, name);
    } else {
        seed["liveCoverUrl"] = QString();
        seed["coverSettled"] = true;
    }

    m_browseDetails = seed;
    m_browseDetailsLoading = true;
    emit browseDetailsChanged();
    releaseLiveArtAwaitingBrowse();     // the last page's game, if it had one

    m_browseReviews.clear();
    m_browseReviewsLoading = false;
    emit browseReviewsChanged();
    setBrowseTrailers({});

    if (!name.isEmpty() && !owned)
        resolveLiveArtwork(name, true);
    queryBrowseDetails(seq, igdbId);
}

void VortexBridge::loadBrowseDetailsForGame(QString name) {
    name = name.trimmed();
    if (name.isEmpty())
        return;
    const int seq = ++m_browseDetailsSeq;

    // The library row first, so an owned game seeds from its own record; the
    // recommendation row otherwise, which carries everything a Discover pick
    // has. Mapped to the keys the IGDB answer uses, so the page reads one shape.
    QVariantMap row = findGameByName(m_gameList, name);
    if (row.isEmpty())
        row = findGameByName(m_recommendationList, name);
    if (row.isEmpty())
        row = findGameByName(m_ownedSteamGames, name);   // owned, not installed

    const auto known = [](const QString &value) {
        return (value.isEmpty() || value == "Unknown" || value == "N/A") ? QString() : value;
    };

    QVariantMap seed;
    seed["name"]       = row.isEmpty() ? name : row.value("name").toString();
    seed["coverUrl"]   = row.value("coverPath").toString();
    // The row's own cover, already judged by applyLiveArtFallback(): not
    // IGDB's unless SteamGridDB has none. applyBrowseDetails() re-judges once
    // IGDB's cover replaces it.
    seed["liveCoverUrl"] = QString();
    seed["coverSettled"] = true;
    seed["developers"] = known(row.value("developer").toString());
    QStringList genres;
    for (const QString &genre : known(row.value("genres").toString()).split(',', Qt::SkipEmptyParts))
        genres << genre.trimmed();
    seed["genres"]      = genres;
    seed["ttbNormally"] = known(row.value("timeToBeat").toString());
    seed["totalRating"] = row.value("rating").toDouble();
    seed["steamAppId"]  = row.value("steamAppId").toInt();

    // An owned, not-installed Steam game shows SteamGridDB's hero and logo
    // ahead of its row's Steam ones, and nothing until SteamGridDB has
    // answered (BrowseDetails.qml). So the lookup starts with the page rather
    // than after IGDB, under the Steam name the row has: IGDB's title can
    // differ, and applyBrowseDetails() keeps this one.
    const bool ownedNotInstalled = row.value("notInstalled").toBool();
    const QString artName = seed.value("name").toString();
    bool lookUp = false;
    if (ownedNotInstalled && !artName.isEmpty()) {
        const QString key = liveArtKey(artName);
        const auto cached = m_liveArtCache.constFind(key);
        if (cached != m_liveArtCache.constEnd()) {
            seed["bannerUrl"] = cached.value().value("liveHeroUrl").toString();
            seed["logoUrl"]   = cached.value().value("liveLogoUrl").toString();
        }
        lookUp = !liveArtCacheIsFresh(artName);
        seed["liveArtName"] = artName;
        seed["artPending"]  = lookUp
            && (m_liveArtPending.contains(key) || !m_liveArtAsked.contains(key));
    }

    m_browseDetails = seed;
    m_browseDetailsLoading = true;
    emit browseDetailsChanged();
    releaseLiveArtAwaitingBrowse();     // the last page's game, if it had one
    if (lookUp)
        resolveLiveArtwork(artName, true);

    m_browseReviews.clear();
    m_browseReviewsLoading = false;
    emit browseReviewsChanged();
    setBrowseTrailers({});

    // An owned game already knows its id from the scan; anything else goes
    // through the offline cache, then one lookup -- ensureMetadata()'s chain.
    long long igdbId = 0;
    if (row.value("matched", true).toBool()) {
        const std::string wanted = make_canonical(seed.value("name").toString().toStdString());
        for (const BridgeGame &bg : m_internalGames) {
            if (bg.igdb_id > 0 && make_canonical(bg.name) == wanted) {
                igdbId = bg.igdb_id;
                break;
            }
        }
    }
    if (igdbId <= 0)
        igdbId = igdb_cached_id_for(seed.value("name").toString().toStdString());
    if (igdbId > 0) {
        queryBrowseDetails(seq, igdbId);
        return;
    }

    // Blocking HTTPS, so off the UI thread like every other lookup in here.
    const std::string lookup = seed.value("name").toString().toStdString();
    QThread *thread = QThread::create([this, seq, lookup]() {
        long long resolved = 0;
        try {
            resolved = igdb_resolve_game(lookup, false).id;
        } catch (...) {}
        QMetaObject::invokeMethod(this, [this, seq, resolved]() {
            if (seq != m_browseDetailsSeq)
                return;                 // the page has moved on to another game
            if (resolved > 0)
                queryBrowseDetails(seq, resolved);
            else
                finishUnresolvedBrowseDetails(seq);
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
}

// IGDB has no answer for this name. The seed is everything there is to show,
// so it stays as it is -- no error, since none of it is wrong -- and a Steam
// game still gets its reviews from the app id the library already knows.
void VortexBridge::finishUnresolvedBrowseDetails(int seq) {
    if (seq != m_browseDetailsSeq)
        return;
    m_browseDetailsLoading = false;
    emit browseDetailsChanged();
    releaseLiveArtAwaitingBrowse();
    const int appId = m_browseDetails.value("steamAppId").toInt();
    if (appId > 0)
        fetchSteamReviews(seq, appId);
    loadBrowseTrailers(seq);
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// Details cache on disk, and the library prefetch
//
// A details page reads IGDB's facts, Steam's reviews and Steam's trailers.
// Each is cached in memory by what it is keyed on, and the lot is saved to
// details_cache.json, so after a restart a page opens on what it showed last
// time. A page uses an entry of any age -- an old review count beats a
// spinner -- and after every library scan prefetchLibraryDetails() fetches
// whatever an installed game is missing or has let go stale.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€

// Everything a details page reads from IGDB's /games, for one game or a batch.
static const char *const kIgdbDetailsFields =
    "id,name,summary,storyline,first_release_date,"
    "total_rating,total_rating_count,aggregated_rating,aggregated_rating_count,"
    "rating,rating_count,cover.image_id,screenshots.image_id,"
    "videos.video_id,videos.name,"
    "artworks.image_id,artworks.width,artworks.height,"
    "genres.name,themes.name,game_modes.name,player_perspectives.name,"
    "platforms.name,involved_companies.company.name,"
    "involved_companies.developer,involved_companies.publisher,"
    "external_games.uid,external_games.external_game_source";

// How long each kind of entry counts as current. IGDB's facts barely move;
// review counts do, daily.
static constexpr qint64 kIgdbDetailsFreshSeconds = 14 * 24 * 60 * 60;
static constexpr qint64 kSteamReviewsFreshSeconds = 24 * 60 * 60;
static constexpr qint64 kSteamTrailersFreshSeconds = 7 * 24 * 60 * 60;
// Entries this old are dropped when the file is read, so games long gone
// from the library and the Discover pages do not pile up forever.
static constexpr qint64 kDetailsCacheMaxAgeSeconds = 90 * 24 * 60 * 60;
static constexpr int kDetailsCacheVersion = 1;
// IGDB caps a query at 500 results; 200 keeps each request small.
static constexpr int kIgdbPrefetchChunk = 200;
// The store's appdetails allows about 200 calls in five minutes.
static constexpr int kSteamPrefetchIntervalMs = 1500;

// A stamp in the future (the clock went backwards) counts as stale, as in
// liveArtCacheIsFresh().
static bool detailsEntryFresh(qint64 at, qint64 maxAge) {
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    return at > 0 && now >= at && now - at < maxAge;
}

fs::path VortexBridge::detailsCachePath() const {
    return m_baseDir / "details_cache.json";
}

void VortexBridge::loadDetailsCache() {
    QFile file(pathToQString(detailsCachePath()));
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    if (root.value("version").toInt() != kDetailsCacheVersion)
        return;                       // an older shape: start over

    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const auto keep = [now](const QJsonObject &entry) {
        const qint64 at = entry.value("at").toVariant().toLongLong();
        return at > 0 && now - at < kDetailsCacheMaxAgeSeconds;
    };

    const QJsonObject igdb = root.value("igdb").toObject();
    for (auto it = igdb.constBegin(); it != igdb.constEnd(); ++it) {
        const QJsonObject entry = it.value().toObject();
        const qlonglong id = it.key().toLongLong();
        if (id <= 0 || !keep(entry))
            continue;
        m_browseDetailsCache.insert(id, { entry.value("game").toString().toUtf8(),
                                          entry.value("ttb").toString().toUtf8() });
        m_browseDetailsAt.insert(id, entry.value("at").toVariant().toLongLong());
    }

    const QJsonObject reviews = root.value("reviews").toObject();
    for (auto it = reviews.constBegin(); it != reviews.constEnd(); ++it) {
        const QJsonObject entry = it.value().toObject();
        const int appId = it.key().toInt();
        if (appId <= 0 || !keep(entry))
            continue;
        m_browseReviewsCache.insert(appId, entry.value("data").toObject().toVariantMap());
        m_browseReviewsAt.insert(appId, entry.value("at").toVariant().toLongLong());
    }

    const QJsonObject trailers = root.value("trailers").toObject();
    for (auto it = trailers.constBegin(); it != trailers.constEnd(); ++it) {
        const QJsonObject entry = it.value().toObject();
        const int appId = it.key().toInt();
        // Entries from before the Metascore came with the trailers have no
        // "metascore" and are fetched again; 0 is Steam's "has none".
        if (appId <= 0 || !keep(entry) || !entry.contains("metascore"))
            continue;
        m_browseTrailersCache.insert(appId, entry.value("movies").toArray().toVariantList());
        m_metascoreCache.insert(appId, entry.value("metascore").toInt());
        m_browseTrailersAt.insert(appId, entry.value("at").toVariant().toLongLong());
    }

    const QJsonObject search = root.value("search").toObject();
    for (auto it = search.constBegin(); it != search.constEnd(); ++it) {
        const QJsonObject entry = it.value().toObject();
        if (it.key().isEmpty() || !keep(entry))
            continue;
        m_steamSearchCache.insert(it.key(), entry.value("appId").toInt());
        m_steamSearchAt.insert(it.key(), entry.value("at").toVariant().toLongLong());
    }

    vlog::line("Details", "Cache loaded: " + std::to_string(m_browseDetailsCache.size())
               + " games, " + std::to_string(m_browseReviewsCache.size()) + " reviews, "
               + std::to_string(m_browseTrailersCache.size()) + " trailer lists");
}

// QSaveFile, so a crash halfway through leaves the last good file in place.
void VortexBridge::saveDetailsCache() const {
    QJsonObject igdb;
    for (auto it = m_browseDetailsCache.constBegin(); it != m_browseDetailsCache.constEnd(); ++it) {
        QJsonObject entry;
        entry["game"] = QString::fromUtf8(it.value().first);
        entry["ttb"]  = QString::fromUtf8(it.value().second);
        entry["at"]   = m_browseDetailsAt.value(it.key());
        igdb.insert(QString::number(it.key()), entry);
    }
    QJsonObject reviews;
    for (auto it = m_browseReviewsCache.constBegin(); it != m_browseReviewsCache.constEnd(); ++it) {
        QJsonObject entry;
        entry["data"] = QJsonObject::fromVariantMap(it.value());
        entry["at"]   = m_browseReviewsAt.value(it.key());
        reviews.insert(QString::number(it.key()), entry);
    }
    QJsonObject trailers;
    for (auto it = m_browseTrailersCache.constBegin(); it != m_browseTrailersCache.constEnd(); ++it) {
        QJsonObject entry;
        entry["movies"] = QJsonArray::fromVariantList(it.value());
        entry["metascore"] = m_metascoreCache.value(it.key());
        entry["at"]     = m_browseTrailersAt.value(it.key());
        trailers.insert(QString::number(it.key()), entry);
    }
    QJsonObject search;
    for (auto it = m_steamSearchCache.constBegin(); it != m_steamSearchCache.constEnd(); ++it) {
        QJsonObject entry;
        entry["appId"] = it.value();
        entry["at"]    = m_steamSearchAt.value(it.key());
        search.insert(it.key(), entry);
    }

    QJsonObject root;
    root["version"]  = kDetailsCacheVersion;
    root["igdb"]     = igdb;
    root["reviews"]  = reviews;
    root["trailers"] = trailers;
    root["search"]   = search;

    QSaveFile file(pathToQString(detailsCachePath()));
    if (!file.open(QIODevice::WriteOnly))
        return;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    if (!file.commit())
        vlog::line("Details", "Could not write details_cache.json");
}

// Answers tend to land in bursts -- a page's three, or a prefetch batch -- so
// they are written once things go quiet rather than once each.
void VortexBridge::scheduleDetailsCacheSave() {
    if (!m_detailsSaveTimer) {
        m_detailsSaveTimer = new QTimer(this);
        m_detailsSaveTimer->setSingleShot(true);
        m_detailsSaveTimer->setInterval(3000);
        connect(m_detailsSaveTimer, &QTimer::timeout, this, [this]() { saveDetailsCache(); });
    }
    m_detailsSaveTimer->start();
}

// Steam's raw trailers as the page plays them: an mp4 as it is, an HLS
// master through this run's TrailerPlaylistServer.
QVariantList VortexBridge::trailersForPage(const QVariantList &raw) {
    QVariantList trailers;
    for (const QVariant &value : raw) {
        const QVariantMap movie = value.toMap();
        QString stream = movie.value("mp4").toString();
        const QString hls = movie.value("hls").toString();
        if (stream.isEmpty() && !hls.isEmpty()) {
            if (!m_network) m_network = new QNetworkAccessManager(this);
            if (!m_trailerServer) {
                m_trailerServer = new TrailerPlaylistServer(m_network, this);
                m_trailerServer->setQuality(m_trailerQuality);
            }
            stream = m_trailerServer->localUrlFor(hls);
        }
        if (stream.isEmpty())
            continue;
        QVariantMap one;
        one["name"]  = movie.value("name").toString();
        one["thumb"] = movie.value("thumb").toString();
        one["url"]   = stream;
        trailers << one;
    }
    return trailers;
}

// Every installed game's details, fetched ahead of its page. IGDB's facts
// for all the stale or missing ones come in one batched query per 200 games;
// Steam's reviews and trailers, one request per app, go through a paced
// queue. Nothing here touches the open page: the entries just land in the
// caches the page reads, and a page that opens meanwhile fetches for itself.
void VortexBridge::prefetchLibraryDetails() {
    if (m_detailsPrefetching)
        return;

    QList<qlonglong> wanted;          // IGDB ids to fetch
    QSet<qlonglong>  seen;
    QSet<qlonglong>  steamLinked;     // non-Steam games: follow IGDB's Steam link
    QList<int>       appIds;
    QSet<int>        seenApps;
    const auto addApp = [&](int appId) {
        if (appId > 0 && !seenApps.contains(appId)) {
            seenApps.insert(appId);
            appIds << appId;
        }
    };

    for (const BridgeGame &bg : m_internalGames) {
        const bool steam = bg.source == "Steam" && bg.appid > 0;
        if (steam)
            addApp(bg.appid);
        if (bg.igdb_id <= 0 || seen.contains(bg.igdb_id))
            continue;
        seen.insert(bg.igdb_id);
        if (!steam)
            steamLinked.insert(bg.igdb_id);

        const auto cached = m_browseDetailsCache.constFind(bg.igdb_id);
        if (cached == m_browseDetailsCache.constEnd()
            || !detailsEntryFresh(m_browseDetailsAt.value(bg.igdb_id), kIgdbDetailsFreshSeconds)) {
            wanted << bg.igdb_id;
        } else if (!steam) {
            addApp(igdbSteamAppId(QJsonDocument::fromJson(cached.value().first)
                                      .array().at(0).toObject()));
        }
    }

    if (wanted.isEmpty()) {
        queueSteamPrefetch(appIds);
        return;
    }

    m_detailsPrefetching = true;
    vlog::line("Details", "Prefetching IGDB details for " + std::to_string(wanted.size())
               + " library games");

    QThread *thread = QThread::create([this, wanted, steamLinked, appIds]() {
        // One pair of answers per chunk; a failed chunk leaves both empty.
        QList<QPair<QByteArray, QByteArray>> answers;
        for (int start = 0; start < wanted.size(); start += kIgdbPrefetchChunk) {
            QStringList ids;
            const int end = std::min<int>(start + kIgdbPrefetchChunk, int(wanted.size()));
            for (int i = start; i < end; ++i)
                ids << QString::number(wanted.at(i));
            const std::string list = "(" + ids.join(',').toStdString() + ")";
            QByteArray games, ttbs;
            try {
                games = QByteArray::fromStdString(igdb_query("games",
                    std::string("fields ") + kIgdbDetailsFields
                    + "; where id = " + list + "; limit 500;"));
                ttbs = QByteArray::fromStdString(igdb_query("game_time_to_beats",
                    "fields game_id,hastily,normally,completely; where game_id = "
                    + list + "; limit 500;"));
            } catch (const std::exception &e) {
                vlog::line("Details", std::string("Prefetch chunk failed: ") + e.what());
                games.clear();
                ttbs.clear();
            } catch (...) {
                games.clear();
                ttbs.clear();
            }
            answers << qMakePair(games, ttbs);
        }

        QMetaObject::invokeMethod(this, [this, answers, steamLinked, appIds]() mutable {
            m_detailsPrefetching = false;
            const qint64 now = QDateTime::currentSecsSinceEpoch();
            int stored = 0;
            QSet<int> seenApps(appIds.begin(), appIds.end());

            for (const auto &answer : answers) {
                // Both are needed: a game cached without its time to beat
                // would show less until the entry ages out, which is worse
                // than leaving it to the page's own request.
                if (answer.first.isEmpty() || answer.second.isEmpty())
                    continue;
                QHash<qlonglong, QJsonObject> ttbById;
                for (const QJsonValue &value : QJsonDocument::fromJson(answer.second).array()) {
                    const QJsonObject ttb = value.toObject();
                    ttbById.insert(ttb.value("game_id").toVariant().toLongLong(), ttb);
                }
                for (const QJsonValue &value : QJsonDocument::fromJson(answer.first).array()) {
                    const QJsonObject game = value.toObject();
                    const qlonglong id = game.value("id").toVariant().toLongLong();
                    if (id <= 0)
                        continue;
                    // Stored in the shape a single-game query answers in, so
                    // queryBrowseDetails() and applyBrowseDetails() read it
                    // exactly as they read their own.
                    QJsonArray gameArray;
                    gameArray.append(game);
                    QJsonArray ttbArray;
                    if (ttbById.contains(id))
                        ttbArray.append(ttbById.value(id));
                    m_browseDetailsCache.insert(id, {
                        QJsonDocument(gameArray).toJson(QJsonDocument::Compact),
                        QJsonDocument(ttbArray).toJson(QJsonDocument::Compact) });
                    m_browseDetailsAt.insert(id, now);
                    ++stored;

                    if (steamLinked.contains(id)) {
                        const int appId = igdbSteamAppId(game);
                        if (appId > 0 && !seenApps.contains(appId)) {
                            seenApps.insert(appId);
                            appIds << appId;
                        }
                    }
                }
            }

            vlog::line("Details", "Prefetched IGDB details for " + std::to_string(stored)
                       + " games");
            if (stored > 0)
                scheduleDetailsCacheSave();
            queueSteamPrefetch(appIds);
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
}

// Reviews and trailers each app is missing or has let go stale, one request
// per tick. A page opening meanwhile never waits on this: it fetches its own.
void VortexBridge::queueSteamPrefetch(const QList<int> &appIds) {
    const auto queued = [this](bool trailers, int appId) {
        for (const SteamPrefetchJob &job : m_steamPrefetchQueue)
            if (job.trailers == trailers && job.appId == appId)
                return true;
        return false;
    };
    for (int appId : appIds) {
        if (!(m_browseReviewsCache.contains(appId)
              && detailsEntryFresh(m_browseReviewsAt.value(appId), kSteamReviewsFreshSeconds))
            && !queued(false, appId))
            m_steamPrefetchQueue.append({ false, appId });
        if (!(m_browseTrailersCache.contains(appId)
              && detailsEntryFresh(m_browseTrailersAt.value(appId), kSteamTrailersFreshSeconds))
            && !queued(true, appId))
            m_steamPrefetchQueue.append({ true, appId });
    }
    if (m_steamPrefetchQueue.isEmpty())
        return;

    vlog::line("Details", "Queued " + std::to_string(m_steamPrefetchQueue.size())
               + " Steam review and trailer requests");
    if (!m_steamPrefetchTimer) {
        m_steamPrefetchTimer = new QTimer(this);
        m_steamPrefetchTimer->setInterval(kSteamPrefetchIntervalMs);
        connect(m_steamPrefetchTimer, &QTimer::timeout, this, [this]() { pumpSteamPrefetch(); });
    }
    if (!m_steamPrefetchTimer->isActive()) {
        pumpSteamPrefetch();          // the first goes now, the rest on the tick
        if (!m_steamPrefetchQueue.isEmpty())
            m_steamPrefetchTimer->start();
    }
}

// seq -1 never matches m_browseDetailsSeq, which is how both fetchers know a
// request is the prefetch's and must leave the page alone.
void VortexBridge::pumpSteamPrefetch() {
    if (!m_steamPrefetchQueue.isEmpty()) {
        const SteamPrefetchJob job = m_steamPrefetchQueue.takeFirst();
        if (job.trailers)
            fetchSteamTrailers(-1, job.appId);
        else
            fetchSteamReviews(-1, job.appId);
    }
    if (m_steamPrefetchQueue.isEmpty()) {
        if (m_steamPrefetchTimer)
            m_steamPrefetchTimer->stop();
        vlog::line("Details", "Steam prefetch queue drained");
    }
}

void VortexBridge::queryBrowseDetails(int seq, qlonglong igdbId) {
    // Asked already this session: the stored answer goes through the same
    // path a fresh one would, so ownership, art and the snapshot are worked
    // out again from what is true now -- only the round trip is skipped.
    const auto cached = m_browseDetailsCache.constFind(igdbId);
    if (cached != m_browseDetailsCache.constEnd()) {
        applyBrowseDetails(seq, cached.value().first, cached.value().second, QString());
        return;
    }

    const std::string id = std::to_string(igdbId);
    const std::string gameBody =
        std::string("fields ") + kIgdbDetailsFields + "; where id = " + id + ";";
    const std::string ttbBody =
        "fields hastily,normally,completely; where game_id = " + id + ";";

    QThread *thread = QThread::create([this, seq, igdbId, gameBody, ttbBody]() {
        QByteArray game, ttb;
        QString error;
        try {
            game = QByteArray::fromStdString(igdb_query("games", gameBody));
            // Time to beat is a nicety; a failure here must not cost the page.
            try {
                ttb = QByteArray::fromStdString(igdb_query("game_time_to_beats", ttbBody));
            } catch (...) {}
        } catch (const std::exception &e) {
            error = QString::fromStdString(e.what());
        }
        QMetaObject::invokeMethod(this, [this, seq, igdbId, game, ttb, error]() {
            // Kept even when the page has moved on, since it is still right.
            // Not a failure, nor an answer missing its time to beat (an empty
            // reply, as against IGDB's "[]" for a game it has none for), so
            // the next open asks again rather than showing less all session.
            if (error.isEmpty() && !ttb.isEmpty()
                && !QJsonDocument::fromJson(game).array().at(0).toObject().isEmpty()) {
                m_browseDetailsCache.insert(igdbId, { game, ttb });
                m_browseDetailsAt.insert(igdbId, QDateTime::currentSecsSinceEpoch());
                scheduleDetailsCacheSave();
            }
            applyBrowseDetails(seq, game, ttb, error);
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
}

void VortexBridge::applyBrowseDetails(int seq, const QByteArray &gameJson,
                                      const QByteArray &ttbJson, const QString &error) {
    if (seq != m_browseDetailsSeq)
        return;                     // the page has moved on to another game

    m_browseDetailsLoading = false;
    const QJsonObject game = QJsonDocument::fromJson(gameJson).array().at(0).toObject();
    if (!error.isEmpty() || game.isEmpty()) {
        vlog::line("Browse", "Details failed: " + error.toStdString());
        m_browseDetails["error"] = QStringLiteral("Could not load this game from IGDB.");
        emit browseDetailsChanged();
        releaseLiveArtAwaitingBrowse();     // no app id is coming
        // A recommendation's seed can already know its Steam app; the reviews
        // do not depend on IGDB, so they are still worth showing.
        const int appId = m_browseDetails.value("steamAppId").toInt();
        if (appId > 0)
            fetchSteamReviews(seq, appId);
        loadBrowseTrailers(seq);
        return;
    }

    const QString name = game.value("name").toString();
    const qlonglong igdbId = game.value("id").toVariant().toLongLong();

    QVariantMap d;
    d["igdbId"]    = igdbId;
    d["name"]      = name;
    d["summary"]   = game.value("summary").toString();
    d["storyline"] = game.value("storyline").toString();

    const qlonglong released = game.value("first_release_date").toVariant().toLongLong();
    if (released > 0) {
        const QDate date = QDateTime::fromSecsSinceEpoch(released).date();
        d["releaseDate"] = date.toString("d MMM yyyy");
        d["year"]        = QString::number(date.year());
    } else {
        d["releaseDate"] = QString();
        d["year"]        = QString();
    }

    const QStringList developers = igdbCompanies(game.value("involved_companies"), "developer");
    const QStringList genres  = igdbNames(game.value("genres"));
    const QStringList themes  = igdbNames(game.value("themes"));
    const QStringList modes   = igdbNames(game.value("game_modes"));
    d["developers"]   = developers.join(", ");
    d["publishers"]   = igdbCompanies(game.value("involved_companies"), "publisher").join(", ");
    d["genres"]       = genres;
    d["themes"]       = themes;
    d["modes"]        = modes;
    d["perspectives"] = igdbNames(game.value("player_perspectives"));
    d["platforms"]    = igdbNames(game.value("platforms"));

    d["totalRating"] = game.value("total_rating").toDouble(0.0);
    d["criticScore"] = game.value("aggregated_rating").toDouble(0.0);
    d["criticCount"] = game.value("aggregated_rating_count").toInt(0);
    d["userScore"]   = game.value("rating").toDouble(0.0);
    d["userCount"]   = game.value("rating_count").toInt(0);

    const QString coverUrl = igdbImageUrl(
        game.value("cover").toObject().value("image_id").toString(), "cover_big");
    d["coverUrl"] = coverUrl;

    QVariantList screenshots;
    for (const QJsonValue &shot : game.value("screenshots").toArray()) {
        const QString imageId = shot.toObject().value("image_id").toString();
        if (imageId.isEmpty())
            continue;
        QVariantMap one;
        one["thumb"] = igdbImageUrl(imageId, "screenshot_med");
        one["full"]  = igdbImageUrl(imageId, "1080p");
        screenshots << one;
    }
    d["screenshots"] = screenshots;

    // IGDB's videos are YouTube ids; the page plays them only when Steam has
    // no trailers of its own (browseTrailers).
    QVariantList youtubeVideos;
    for (const QJsonValue &entry : game.value("videos").toArray()) {
        const QJsonObject video = entry.toObject();
        const QString videoId = video.value("video_id").toString();
        if (videoId.isEmpty())
            continue;
        QVariantMap one;
        one["id"]    = videoId;
        one["name"]  = video.value("name").toString();
        one["thumb"] = QStringLiteral("https://i.ytimg.com/vi/%1/hqdefault.jpg").arg(videoId);
        youtubeVideos << one;
    }
    d["youtubeVideos"] = youtubeVideos;

    // IGDB's banner, the last resort after SteamGridDB and Steam's CDN. Its
    // artworks are community uploads of any shape -- Portal 2's first is its
    // square icon -- so only a genuinely wide one counts, by FrostedHero's
    // 1.6 test; screenshots are the fallback.
    QString heroUrl;
    for (const QJsonValue &entry : game.value("artworks").toArray()) {
        const QJsonObject artwork = entry.toObject();
        if (artwork.value("width").toInt() > artwork.value("height").toInt() * 1.6) {
            heroUrl = igdbImageUrl(artwork.value("image_id").toString(), "1080p");
            if (!heroUrl.isEmpty())
                break;
        }
    }
    if (heroUrl.isEmpty() && !screenshots.isEmpty())
        heroUrl = screenshots.first().toMap().value("full").toString();
    d["heroUrl"] = heroUrl;

    // Steam is external_game_source 1 -- the same mapping igdb_resolve_game()
    // uses for its appid lookup.
    int steamAppId = igdbSteamAppId(game);
    // The seed's app id came from Steam itself (the library or recommendation
    // row), so it wins: IGDB may link another edition, or nothing at all.
    const int seededAppId = m_browseDetails.value("steamAppId").toInt();
    if (seededAppId > 0)
        steamAppId = seededAppId;
    d["steamAppId"] = steamAppId;

    const QJsonObject ttb = QJsonDocument::fromJson(ttbJson).array().at(0).toObject();
    const qlonglong ttbNormally = ttb.value("normally").toVariant().toLongLong();
    d["ttbHastily"]    = hoursLabel(ttb.value("hastily").toVariant().toLongLong());
    d["ttbNormally"]   = hoursLabel(ttbNormally);
    d["ttbCompletely"] = hoursLabel(ttb.value("completely").toVariant().toLongLong());

    // Owned under a different spelling (Steam's store name, a folder name):
    // hearts and the played ledger are keyed on the library's own name.
    const QVariantMap owned = findGameByName(m_gameList, name);
    d["ownedName"] = owned.value("name").toString();

    // The banner and logo ahead of IGDB's: an owned game's own Images/ art,
    // else the live lookup's -- SteamGridDB, then Steam's CDN for a Steam
    // game. Until that answers, artPending keeps IGDB's banner off screen so
    // it is not shown only to be swapped out.
    //
    // An owned, not-installed game's lookup started with the page, under its
    // Steam name (loadBrowseDetailsForGame()); what it has so far carries over
    // rather than being asked again under IGDB's title.
    const QString artName = m_browseDetails.value("liveArtName").toString();
    const QString key = liveArtKey(name);
    bool lookUp = false;
    if (!owned.isEmpty()) {
        d["bannerUrl"] = owned.value("heroPath").toString();
        d["logoUrl"]   = owned.value("logoPath").toString();
    } else if (!artName.isEmpty()) {
        d["liveArtName"] = artName;
        d["bannerUrl"]   = m_browseDetails.value("bannerUrl");
        d["logoUrl"]     = m_browseDetails.value("logoUrl");
    } else {
        const auto cached = m_liveArtCache.constFind(key);
        if (cached != m_liveArtCache.constEnd()) {
            d["bannerUrl"] = cached.value().value("liveHeroUrl").toString();
            d["logoUrl"]   = cached.value().value("liveLogoUrl").toString();
        }
        lookUp = !name.isEmpty() && !liveArtCacheIsFresh(name);
    }
    d["artPending"] = artName.isEmpty() || !owned.isEmpty()
        ? lookUp && (m_liveArtPending.contains(key) || !m_liveArtAsked.contains(key))
        : m_liveArtPending.contains(liveArtKey(artName));
    // d's coverUrl is IGDB's now: shown for an owned game as before, and for
    // any other only once SteamGridDB has answered with no grid.
    if (!owned.isEmpty() || name.isEmpty()) {
        d["liveCoverUrl"] = QString();
        d["coverSettled"] = true;
    } else {
        setBrowseCover(d, artName.isEmpty() ? name : artName);
    }

    m_browseDetails = d;
    emit browseDetailsChanged();

    // Discover-shaped, so the wishlist, favourite and played paths can store
    // it exactly as they store a recommendation.
    QVariantMap snapshot;
    snapshot["name"]       = name;
    snapshot["igdbId"]     = igdbId;
    snapshot["source"]     = "IGDB";
    snapshot["developer"]  = developers.isEmpty() ? QStringLiteral("Unknown") : developers.first();
    snapshot["rating"]     = d.value("totalRating");
    snapshot["genres"]     = genres.isEmpty() ? QStringLiteral("Unknown") : genres.join(", ");
    const QStringList tags = genres + themes;
    snapshot["tags"]       = tags.isEmpty() ? QStringLiteral("Unknown") : tags.join(", ");
    snapshot["timeToBeat"] = ttbNormally > 0
                             ? QString::number(ttbNormally / 3600) + " Hours"
                             : QStringLiteral("N/A");
    snapshot["steamAppId"] = steamAppId;
    snapshot["coverUrl"]   = coverUrl;
    snapshot["coverPath"]  = coverUrl;
    snapshot["heroPath"]   = heroUrl.isEmpty() ? coverUrl : heroUrl;
    snapshot["logoPath"]   = QString();
    snapshot["releasedAt"] = d.value("releaseDate");
    snapshot["playtime"]   = "Not in library";
    snapshot["lastPlayed"] = "N/A";
    snapshot["installDir"] = QString();
    snapshot["status"]     = 0.0;
    snapshot["matched"]    = false;

    bool replaced = false;
    for (QVariant &entry : m_browseSnapshots) {
        if (entry.toMap().value("igdbId").toLongLong() == igdbId) {
            entry = snapshot;
            replaced = true;
            break;
        }
    }
    if (!replaced)
        m_browseSnapshots << snapshot;

    // After the snapshot is in, so finishLiveArtwork() finds its Steam app id
    // -- both for a lookup starting only now and for one that started with
    // the page and has been waiting on that id.
    if (lookUp)
        resolveLiveArtwork(name, true);
    releaseLiveArtAwaitingBrowse(name);

    QVariantMap meta;
    meta["igdbId"]     = igdbId;
    meta["developer"]  = snapshot.value("developer");
    meta["rating"]     = d.value("totalRating");
    meta["ttbSeconds"] = ttbNormally;
    meta["genres"]     = genres;
    meta["themes"]     = themes;
    meta["modes"]      = modes;
    meta["releaseYear"] = release_year_from_epoch(released);
    m_browseMetadata.insert(QString::fromStdString(make_canonical(name.toStdString())), meta);

    if (steamAppId > 0)
        fetchSteamReviews(seq, steamAppId);
    loadBrowseTrailers(seq);
}

// Steam's trailers for the open page: by IGDB's Steam app id when there is
// one, else by Steam's own store search, which finds the many games sold on
// Steam that IGDB has no Steam link for. The search is fuzzy -- "Alan Wake 2"
// answers with a Beat Saber DLC -- so only a canonical-name match counts.
void VortexBridge::loadBrowseTrailers(int seq) {
    if (seq != m_browseDetailsSeq)
        return;
    const int appId = m_browseDetails.value("steamAppId").toInt();
    if (appId > 0) {
        fetchSteamTrailers(seq, appId);
        return;
    }

    const QString name = m_browseDetails.value("name").toString();
    const QString key = QString::fromStdString(make_canonical(name.toStdString()));
    if (key.isEmpty())
        return;
    const auto cached = m_steamSearchCache.constFind(key);
    if (cached != m_steamSearchCache.constEnd()) {
        if (cached.value() > 0) {
            adoptSearchedSteamAppId(seq, cached.value());
            fetchSteamTrailers(seq, cached.value());
        }
        return;
    }

    setBrowseTrailers({}, true);
    if (!m_network) m_network = new QNetworkAccessManager(this);

    QUrl url(QStringLiteral("https://store.steampowered.com/api/storesearch/"));
    QUrlQuery query;
    query.addQueryItem("term", name);
    query.addQueryItem("cc", "us");
    query.addQueryItem("l", "english");
    url.setQuery(query);
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, "VortexLauncher/1.0");

    QNetworkReply *reply = m_network->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, seq, key]() {
        reply->deleteLater();
        // Not cached, so the next open asks Steam again.
        if (reply->error() != QNetworkReply::NoError) {
            if (seq == m_browseDetailsSeq)
                setBrowseTrailers({});
            return;
        }

        int found = 0;
        const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
        for (const QJsonValue &value : root.value("items").toArray()) {
            const QJsonObject item = value.toObject();
            if (item.value("type").toString() == "app"
                && QString::fromStdString(make_canonical(
                       item.value("name").toString().toStdString())) == key) {
                found = item.value("id").toInt();
                break;
            }
        }
        m_steamSearchCache.insert(key, found);
        m_steamSearchAt.insert(key, QDateTime::currentSecsSinceEpoch());
        scheduleDetailsCacheSave();
        if (seq != m_browseDetailsSeq)
            return;
        if (found > 0) {
            adoptSearchedSteamAppId(seq, found);
            fetchSteamTrailers(seq, found);
        } else {
            setBrowseTrailers({});
        }
    });
}

// A Steam game IGDB has no Steam link for, found by the store search above
// on an exact canonical-name match. The page takes its app id as if IGDB had
// given it -- Check on Steam (BrowseDetails.qml shows it only for a game with
// an app id), Steam's reviews -- and so does the page's snapshot, which the
// wishlist, favourite and played paths store.
void VortexBridge::adoptSearchedSteamAppId(int seq, int appId) {
    if (seq != m_browseDetailsSeq || appId <= 0
        || m_browseDetails.value("steamAppId").toInt() > 0)
        return;
    m_browseDetails["steamAppId"] = appId;
    emit browseDetailsChanged();

    const qlonglong igdbId = m_browseDetails.value("igdbId").toLongLong();
    for (QVariant &entry : m_browseSnapshots) {
        QVariantMap snapshot = entry.toMap();
        if (igdbId > 0 && snapshot.value("igdbId").toLongLong() == igdbId) {
            snapshot["steamAppId"] = appId;
            entry = snapshot;
            break;
        }
    }

    fetchSteamReviews(seq, appId);
}

// The open page's critic score as Steam gives it: Metacritic's Metascore for
// the PC version, 0 for a game without one. DetailsFormat.js prefers it to
// IGDB's critic score, which stays on the page as the fallback.
void VortexBridge::setBrowseMetascore(int seq, int score) {
    if (seq != m_browseDetailsSeq || score <= 0
        || m_browseDetails.value("metascore").toInt() == score)
        return;
    m_browseDetails["metascore"] = score;
    emit browseDetailsChanged();
}

// Steam's trailers and, from the same request, its Metascore.
// seq -1 is the library prefetch (pumpSteamPrefetch), which never touches the
// page. A page takes a cached list of any age; the prefetch only a fresh one,
// and fetches a stale one again.
void VortexBridge::fetchSteamTrailers(int seq, int appId) {
    const bool forPage = seq >= 0;
    const auto cached = m_browseTrailersCache.constFind(appId);
    if (cached != m_browseTrailersCache.constEnd()
        && (forPage || detailsEntryFresh(m_browseTrailersAt.value(appId),
                                         kSteamTrailersFreshSeconds))) {
        if (seq == m_browseDetailsSeq)
            setBrowseTrailers(trailersForPage(cached.value()));
        setBrowseMetascore(seq, m_metascoreCache.value(appId));
        return;
    }

    if (seq == m_browseDetailsSeq)
        setBrowseTrailers({}, true);
    if (!m_network) m_network = new QNetworkAccessManager(this);

    QUrl url(QStringLiteral("https://store.steampowered.com/api/appdetails"));
    url.setQuery(QStringLiteral("appids=%1&filters=movies,metacritic").arg(appId));
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, "VortexLauncher/1.0");

    QNetworkReply *reply = m_network->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, seq, appId]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            if (seq == m_browseDetailsSeq)
                setBrowseTrailers({});
            return;
        }

        const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
        const QJsonObject app = root.value(QString::number(appId)).toObject();
        const int metascore = app.value("data").toObject().value("metacritic")
                                  .toObject().value("score").toInt();

        // Steam moved its trailers to adaptive streams in 2025 and dropped
        // the mp4 links; older answers still carry them, and either plays.
        // Kept as Steam gives them; trailersForPage() picks the stream.
        QVariantList raw;
        for (const QJsonValue &value : app.value("data").toObject().value("movies").toArray()) {
            const QJsonObject movie = value.toObject();
            const QJsonObject mp4 = movie.value("mp4").toObject();
            QString stream = mp4.value("max").toString();
            if (stream.isEmpty())
                stream = mp4.value("480").toString();
            const QString hls = movie.value("hls_h264").toString();
            if (stream.isEmpty() && hls.isEmpty())
                continue;
            QVariantMap one;
            one["name"]  = movie.value("name").toString();
            one["thumb"] = movie.value("thumbnail").toString();
            one["mp4"]   = stream;
            one["hls"]   = hls;
            raw << one;
        }
        // Kept even when the page has moved on, since it is still right.
        m_browseTrailersCache.insert(appId, raw);
        m_metascoreCache.insert(appId, metascore);
        m_browseTrailersAt.insert(appId, QDateTime::currentSecsSinceEpoch());
        scheduleDetailsCacheSave();
        if (seq == m_browseDetailsSeq)
            setBrowseTrailers(trailersForPage(raw));
        setBrowseMetascore(seq, metascore);
    });
}

QVariantMap VortexBridge::trailerSeek(QString url, qint64 positionMs) const {
    return m_trailerServer ? m_trailerServer->seek(url, positionMs) : QVariantMap();
}

QVariantMap VortexBridge::trailerQualities(QString url) const {
    return m_trailerServer ? m_trailerServer->qualities(url) : QVariantMap();
}

QString VortexBridge::youtubePageUrl() {
    if (!m_network) m_network = new QNetworkAccessManager(this);
    if (!m_trailerServer) {
        m_trailerServer = new TrailerPlaylistServer(m_network, this);
        m_trailerServer->setQuality(m_trailerQuality);
    }
    return m_trailerServer->youtubePageUrl();
}

void VortexBridge::setBrowseTrailers(const QVariantList &trailers, bool loading) {
    if (trailers == m_browseTrailers && loading == m_browseTrailersLoading)
        return;
    m_browseTrailers = trailers;
    m_browseTrailersLoading = loading;
    emit browseTrailersChanged();
}

// seq -1 is the library prefetch, as for fetchSteamTrailers().
void VortexBridge::fetchSteamReviews(int seq, int appId) {
    // Cached: nothing in it depends on anything but the app, so it goes
    // straight up -- at any age for a page, only fresh for the prefetch.
    const bool forPage = seq >= 0;
    const auto cached = m_browseReviewsCache.constFind(appId);
    if (cached != m_browseReviewsCache.constEnd()
        && (forPage || detailsEntryFresh(m_browseReviewsAt.value(appId),
                                         kSteamReviewsFreshSeconds))) {
        if (seq == m_browseDetailsSeq) {
            m_browseReviewsLoading = false;
            m_browseReviews = cached.value();
            emit browseReviewsChanged();
        }
        return;
    }

    if (seq == m_browseDetailsSeq) {
        m_browseReviewsLoading = true;
        emit browseReviewsChanged();
    }

    if (!m_network) m_network = new QNetworkAccessManager(this);

    // Steam retired /appreviews/<id>?json=1 in late 2026: it now 302s to
    // the store front page for every app. The store's own review widget
    // reads /ajaxappreviews/, which answers the same JSON with no cookies.
    // filter=summary is the store's "most helpful" order.
    QUrl url(QStringLiteral("https://store.steampowered.com/ajaxappreviews/%1").arg(appId));
    url.setQuery(QStringLiteral("filter=summary&language=english&review_type=all"
                                "&purchase_type=all&cursor=*&num_per_page=10"));
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, "VortexLauncher/1.0");

    QNetworkReply *reply = m_network->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, seq, appId]() {
        reply->deleteLater();

        QVariantMap result;
        const QJsonObject root = reply->error() == QNetworkReply::NoError
            ? QJsonDocument::fromJson(reply->readAll()).object() : QJsonObject();

        if (root.value("success").toInt() != 1) {
            // Not cached, so the next open asks Steam again.
            if (seq != m_browseDetailsSeq)
                return;
            m_browseReviewsLoading = false;
            result["error"] = QStringLiteral("Steam reviews are unavailable right now.");
            m_browseReviews = result;
            emit browseReviewsChanged();
            return;
        }

        const QJsonObject summary = root.value("query_summary").toObject();
        result["summary"]  = summary.value("review_score_desc").toString();
        result["positive"] = summary.value("total_positive").toInt();
        result["negative"] = summary.value("total_negative").toInt();
        result["total"]    = summary.value("total_reviews").toInt();

        QVariantList reviews;
        for (const QJsonValue &value : root.value("reviews").toArray()) {
            const QJsonObject review = value.toObject();
            const QString text = review.value("review").toString().trimmed();
            if (text.isEmpty())
                continue;
            QVariantMap one;
            one["text"]    = text;
            one["votedUp"] = review.value("voted_up").toBool();
            one["votesUp"] = review.value("votes_up").toInt();
            one["date"]    = QDateTime::fromSecsSinceEpoch(
                review.value("timestamp_created").toVariant().toLongLong())
                .date().toString("d MMM yyyy");
            const int minutes = review.value("author").toObject()
                                    .value("playtime_forever").toInt();
            one["hours"]   = QString::number(minutes / 60.0, 'f', 1);
            reviews << one;
        }
        result["reviews"] = reviews;
        // Kept even when the page has moved on, since it is still right.
        m_browseReviewsCache.insert(appId, result);
        m_browseReviewsAt.insert(appId, QDateTime::currentSecsSinceEpoch());
        scheduleDetailsCacheSave();
        if (seq != m_browseDetailsSeq)
            return;
        m_browseReviewsLoading = false;
        m_browseReviews = result;
        emit browseReviewsChanged();
    });
}

bool VortexBridge::isFavorite(QString name) const {
    return !name.isEmpty() && get_game_preference(name.toStdString()) > 0.0;
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// Add to Played â€” history Vortex never saw
//
// The played ledger only ever learned about games from recorded playtime, so a
// game finished on a console or a friend's PC could never appear. These rows
// are flagged `manual`, carry no playtime, and are the only ledger rows that
// can be taken back off: recorded play is history, a click is a claim.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
QVariantMap VortexBridge::snapshotFromLists(const QString &name) const {
    QVariantMap snapshot = findGameByName(m_gameList, name);
    if (snapshot.isEmpty())
        snapshot = findGameByName(m_browseSnapshots, name);
    if (snapshot.isEmpty())
        snapshot = findGameByName(m_recommendationList, name);
    if (snapshot.isEmpty())
        snapshot = findGameByName(m_wishlist, name);
    if (snapshot.isEmpty())
        snapshot = findGameByName(m_favoriteSnapshots, name);
    if (snapshot.isEmpty())
        snapshot = bareSnapshotFor(name);
    return snapshot;
}

QString VortexBridge::playedState(QString name) const {
    const QVariantMap row = findGameByName(playedGames(), name);
    if (row.isEmpty())
        return QStringLiteral("none");
    if (row.value("playtimeSeconds").toLongLong() > 0)
        return QStringLiteral("tracked");
    return row.value("manual").toBool() ? QStringLiteral("manual")
                                        : QStringLiteral("none");
}

bool VortexBridge::togglePlayed(QString name) {
    name = name.trimmed();
    if (name.isEmpty())
        return false;

    const QString state = playedState(name);
    if (state == QLatin1String("tracked"))
        return false;

    const std::string wanted = make_canonical(name.toStdString());

    if (state == QLatin1String("manual")) {
        for (int i = m_playedLedger.size() - 1; i >= 0; --i) {
            const QVariantMap row = m_playedLedger[i].toMap();
            if (row.value("manual").toBool()
                && make_canonical(row.value("name").toString().toStdString()) == wanted)
                m_playedLedger.removeAt(i);
        }
        savePlayedLedger();
        writeManualPlayed();
        emit playedGamesChanged();
        return false;
    }

    QVariantMap row = snapshotFromLists(name);
    for (const char *key : { "score", "reason", "inspiredBy", "section",
                             "similarity", "installed", "wishlisted" })
        row.remove(key);
    const QString rowName = row.value("name").toString().isEmpty()
                            ? name : row.value("name").toString();

    // The IGDB id is what lets the recommender find the game's genres, and
    // what keeps the key apart from a stats-seeded igdb_ row for the same id.
    qlonglong igdbId = row.value("igdbId").toLongLong();
    if (igdbId <= 0)
        igdbId = igdb_cached_id_for(rowName.toStdString());

    row["key"] = igdbId > 0
        ? QStringLiteral("manual_igdb_%1").arg(igdbId)
        : QStringLiteral("manual_") + QString::fromStdString(wanted);
    row["name"]            = rowName;
    row["igdbId"]          = igdbId;
    row["manual"]          = true;
    row["addedAt"]         = static_cast<qlonglong>(QDateTime::currentSecsSinceEpoch());
    row["playtimeSeconds"] = 0;
    row["playtime"]        = formatPlaytimeLabel(0);
    row["lastPlayed"]      = QStringLiteral("N/A");
    row["lastPlayedAt"]    = 0;
    row["installDir"]      = QString();
    row["matched"]         = false;
    row["status"]          = 0.0;
    bindArtworkFromCache(m_baseDir, rowName, row);
    prepareLiveArtwork(row);

    // Browse already holds the full IGDB record; game_metadata.txt is where
    // sync_local_data.py reads genres from, and a game with none would add
    // nothing to the taste profile.
    QVariantMap meta = m_browseMetadata.value(QString::fromStdString(wanted));
    if (meta.isEmpty())
        meta = m_browseMetadata.value(
            QString::fromStdString(make_canonical(rowName.toStdString())));
    if (igdbId > 0 && !meta.isEmpty()) {
        const auto toStd = [](const QVariant &list) {
            std::vector<std::string> out;
            for (const QString &item : list.toStringList())
                out.push_back(item.toStdString());
            return out;
        };
        GameMetadata data;
        data.igdb_id              = igdbId;
        data.developer            = meta.value("developer").toString().toStdString();
        data.rating               = meta.value("rating").toDouble();
        data.time_to_beat_seconds = meta.value("ttbSeconds").toLongLong();
        data.all_genres           = toStd(meta.value("genres"));
        data.themes               = toStd(meta.value("themes"));
        data.game_modes           = toStd(meta.value("modes"));
        data.release_year         = meta.value("releaseYear").toInt();
        save_game_metadata(data);
    }

    m_playedLedger << row;
    savePlayedLedger();
    writeManualPlayed();
    emit playedGamesChanged();
    // No loadRecommendations(), same as a heart: the next refresh picks it up.
    return true;
}

void VortexBridge::writeManualPlayed() const {
    std::ofstream out(m_baseDir / "manual_played.txt");
    if (!out) return;

    out << "# Games marked played by hand from the Browse page.\n";
    out << "# Written by the launcher; read by analytics/sync_local_data.py.\n";
    out << "# Format: NAME|IGDB_ID|ADDED_AT_EPOCH\n";
    for (const QVariant &entry : m_playedLedger) {
        const QVariantMap row = entry.toMap();
        if (!row.value("manual").toBool())
            continue;
        QString name = row.value("name").toString();
        name.replace('|', ' ');
        out << name.toStdString() << "|" << row.value("igdbId").toLongLong()
            << "|" << row.value("addedAt").toLongLong() << "\n";
    }
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// initialize â€” called by the QML mood picker; stores mood then kicks off scan.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
void VortexBridge::initialize(int mood) {
    m_currentMood = mood;
    emit moodChanged();
    loadGames();

    // Downloads already under way -- started before the launcher was, or left
    // running from a previous session -- get their wave back as well.
    QThread *thread = QThread::create([this]() {
        std::vector<int> pending;
        for (int appid : steam_pending_install_appids()) {
            // Steam can leave a manifest behind after a cancelled download
            // (StateFlags 514, but the client says Uninstalled). Following it
            // would show "starting" for half an hour on nothing.
            if (steam_install_progress(appid).phase == SteamInstallStatus::Phase::NotInstalled) {
                vlog::line("SteamInstall", "Ignoring a leftover manifest: appid " +
                                               std::to_string(appid) + " -- Steam says not installed");
                continue;
            }
            pending.push_back(appid);
        }
        QMetaObject::invokeMethod(this, [this, pending]() {
            for (int appid : pending) {
                vlog::line("SteamInstall", "Following an install already under way: appid " +
                                               std::to_string(appid));
                trackSteamInstall(appid, QStringLiteral("steam"));
            }
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// setMood â€” mood change from the settings panel, after startup.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
void VortexBridge::setMood(int mood) {
    if (mood == m_currentMood)
        return;
    m_currentMood = mood;
    emit moodChanged();
    // Debounced, so clicking through all four chips to see what they do costs
    // one Python run rather than four.
    loadRecommendations();
}

// Moves refreshArtwork()'s downloads from `staging` over the art in `live`,
// slot by slot: a grid, hero or logo folder replaces the live one only when
// SteamGridDB filled it, so a game it sent nothing for this time -- offline,
// a refused key, or no art of that kind upstream -- keeps what it had. The
// staging folder's state file (the "steam_appid" and "match" marks, and the
// empty-answer stamps) goes with the art. Returns the games given new art;
// `staging` is deleted either way.
static int swapInRefreshedArt(const fs::path &staging, const fs::path &live,
                              const std::vector<BridgeGame> &games) {
    // steamgriddb_manager.cpp's kStateFileName.
    static const char *const kSgdbStateFile = ".sgdb_state";
    int replaced = 0;
    std::set<std::string> seen;
    for (const BridgeGame &bg : games) {
        const std::string folder = steamgriddb_image_folder_name(bg.name);
        if (!seen.insert(folder).second)
            continue;
        const fs::path from = staging / fs::u8path(folder);
        const fs::path to   = live / fs::u8path(folder);
        std::error_code ec;
        if (!fs::is_directory(from, ec))
            continue;

        bool any = false;
        for (const char *slot : { "grid", "logo", "hero" }) {
            const fs::path src = from / slot;
            if (!fs::is_directory(src, ec) || fs::is_empty(src, ec))
                continue;
            const fs::path dst = to / slot;
            std::lock_guard<std::mutex> lock(artFolderMutex());
            fs::create_directories(to, ec);
            fs::remove_all(dst, ec);
            ec.clear();
            fs::rename(src, dst, ec);
            if (ec) {
                // Images/ on another volume than the staging folder, or a
                // file held open: copy instead.
                ec.clear();
                fs::copy(src, dst, fs::copy_options::recursive
                                       | fs::copy_options::overwrite_existing, ec);
            }
            if (ec) {
                vlog::line("Artwork", bg.name + ": could not replace " + slot + ": "
                                          + ec.message());
                continue;
            }
            any = true;
        }
        if (!any)
            continue;
        ++replaced;
        const fs::path state = from / kSgdbStateFile;
        if (fs::exists(state, ec))
            fs::copy_file(state, to / kSgdbStateFile,
                          fs::copy_options::overwrite_existing, ec);
    }
    std::error_code ec;
    fs::remove_all(staging, ec);
    return replaced;
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// loadGames â€” full scan on a background QThread, in three passes.
//
//  1. Filesystem only: Steam manifests + local_game_dirs.txt. Publishes the
//     game list immediately, so the library is on screen and usable while the
//     rest runs.
//  2. IGDB: resolve each title and pull its metadata.
//  3. SteamGridDB: download missing artwork, reporting per-game progress.
//
// Passes 2 and 3 update rows in place (updateGameRow) instead of republishing
// the list, so the grid is never rebuilt underneath the user.
//
// This used to be one pass that fetched everything before showing anything,
// behind a full-screen modal spinner. On a machine with cold caches that meant
// minutes of an app that looked hung.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
void VortexBridge::loadGames() {
    // Guard: only one scan at a time. A request that arrives mid-scan (e.g. a
    // folder added from the settings panel) is queued instead of dropped --
    // otherwise the in-flight scan, which started before the new folder was
    // written, would leave those games missing until the next launch.
    //
    // A rename still resolving holds the scan back the same way: its playtime
    // rekey has to land before the Steam baseline import below looks for a row
    // under the new key, or Steam's total is imported a second time.
    if (m_isLoading || m_renamesInFlight > 0) {
        m_rescanQueued = true;
        return;
    }
    setLoading(true);
    setScanProgress(true, "Finding games", 0, 0);
    refreshPs4Version();
    // The scan's end queues the prefetch again from the final rows.
    m_steamPrefetchQueue.clear();
    // Taken here, past the queueing above, so a refresh asked for mid-scan
    // goes to the rescan that scan queues.
    const bool refreshArt = std::exchange(m_artRefreshRequested, false);

    const fs::path baseDir    = m_baseDir;   // capture by value for lambda
    const fs::path imagesRoot = baseDir / "Images";
    // Snapshot, not the member: the scan thread must not read m_removed while
    // the main thread could be appending to it. A removal made during the scan
    // is picked up by the rescan removeFromLibrary() queues.
    const QVariantList removedSnapshot = m_removed;

    QThread *thread = QThread::create([this, baseDir, imagesRoot, removedSnapshot,
                                       refreshArt]() {
        // Whatever happens below -- an exception, or an early return added
        // later -- the UI must not be left with a progress strip that never
        // clears and a loading flag that never drops. A scope guard rather
        // than a call before each return, because the latter is what rots.
        struct ScanGuard {
            VortexBridge *bridge;
            bool refreshArt;
            // Disarmed once the normal delivery below takes over clearing the
            // state. Without this the guard still fires after delivery, and
            // because delivery may start a queued rescan, its clean-up would
            // land on the NEW scan and switch off a progress strip that had
            // just legitimately come back on.
            bool armed = true;

            ~ScanGuard() {
                if (!armed) return;
                QMetaObject::invokeMethod(bridge, [b = bridge, art = refreshArt]() {
                    b->setScanProgress(false, QString(), 0, 0);
                    if (b->isLoading()) b->setLoading(false);
                    if (art)
                        b->finishArtworkRefresh(
                            false, QStringLiteral("The scan stopped before the artwork "
                                                  "was downloaded."));
                }, Qt::QueuedConnection);
            }
        } guard{ this, refreshArt };

        const auto scanStart = std::chrono::steady_clock::now();

        // --- Pass 1: filesystem only -------------------------------------
        // Deliberately no IGDB resolution here. That is a network round trip
        // per game and used to sit between the user and seeing anything at
        // all; the titles are already known from Steam manifests and folder
        // names, so there is no reason to wait for the network to show them.
        vlog::phase("Scanning for games");

        std::vector<SteamGame> steamGames = read_installed_steam_games(false);
        std::vector<temp_GameEntry> localEntries;
        for (const fs::path &dir : readLocalGameDirectories(baseDir))
            scan_directory_for_games(dir, localEntries, false);
        // Riot's own install list, so VALORANT is found wherever the Riot
        // Client put it, no folder needed.
        const std::vector<RiotGame> riotGames = read_installed_riot_games(true);
        std::vector<bool> riotListed(riotGames.size(), false);
        // Epic's: the Epic Games Launcher's manifests plus whatever Legendary
        // installed for Vortex. One game installed both ways (imported into
        // Legendary from the launcher) is listed once, as Legendary's.
        vlog::phase("Epic games");
        const std::vector<EpicGame> epicGames = collectEpicInstalls();
        std::vector<bool> epicListed(epicGames.size(), false);
        const auto epicRow = [](BridgeGame &bg, const EpicGame &g) {
            bg.source           = "Epic";
            bg.name             = g.displayName;
            bg.installDir       = g.installDir;
            bg.epicAppName      = g.appName;
            bg.epicNamespace    = g.catalogNamespace;
            bg.epicItemId       = g.catalogItemId;
            bg.epicViaLegendary = g.viaLegendary;
            bg.isEa = bg.isRiot = false;
            if (!g.launchExe.empty())
                bg.gamePath = g.installDir / fs::u8path(g.launchExe);
        };

        // Games the user removed from the library are dropped HERE, before
        // either vector exists, rather than when the QVariantList is built:
        // updateGameRow() writes m_gameList by position, so m_internalGames and
        // m_gameList have to stay index-parallel, and they only do if both are
        // built from the same filtered set.
        // The user's own titles go on here, in pass 1, so every pass after it
        // -- the IGDB search, the SteamGridDB search, the artwork folder --
        // works from the name the user chose.
        const QHash<QString, std::string> overrides = readNameOverrides();
        auto applyOverride = [&overrides](BridgeGame &bg) {
            bg.scannedName = bg.name;
            const auto it = overrides.constFind(overrideKey(bg.installDir));
            if (it != overrides.constEnd()) {
                bg.name       = *it;
                bg.customName = *it;
            }
        };

        std::vector<BridgeGame> internalGames;
        // Whose licence an install uses is in its manifest; anyone but the
        // signed-in account means a family member lent it. Unknown account
        // (Steam never signed in here): no badges rather than wrong ones.
        const unsigned long long me = steam_current_steamid();
        int familyInstalls = 0;
        for (const SteamGame &g : steamGames) {
            BridgeGame bg;
            bg.name       = g.name;
            bg.source     = "Steam";
            bg.appid      = g.appid;
            bg.igdb_id    = g.igdb_id;
            bg.installDir = g.installDir;
            if (me != 0 && g.lastOwner != 0 && g.lastOwner != me) {
                bg.sharedBy = g.lastOwner;
                ++familyInstalls;
            }
            if (isRemovedIn(removedSnapshot, bg)) continue;
            applyOverride(bg);
            internalGames.push_back(std::move(bg));
        }
        vlog::line("Library", "family shared installs: " + std::to_string(familyInstalls) +
                                  (me == 0 ? " (signed-in Steam account unknown)" : ""));
        for (const temp_GameEntry &g : localEntries) {
            BridgeGame bg;
            bg.name       = g.name;
            bg.source     = "Local";
            bg.igdb_id    = g.igdb_id;
            bg.installDir = g.installDir;
            bg.gamePath   = g.gamePath;
            // A local folder that is a Riot install (D:\Riot Games added as a
            // game folder) is that game, not a second copy of it. Marked
            // before the removed check, so a removed one stays removed.
            for (size_t r = 0; r < riotGames.size() && !bg.isRiot; ++r)
                if (riot_install_matches(riotGames[r], bg.installDir)) {
                    bg.isRiot = riotListed[r] = true;
                    bg.name   = riotGames[r].title; // not the folder's name
                }
            // Likewise an Epic install in a scanned folder (D:\Games\Control)
            // is the Epic game, launched through Epic, not a local copy.
            for (size_t e = 0; e < epicGames.size() && bg.source != "Epic"; ++e)
                if (!bg.isRiot && epic_install_matches(epicGames[e], bg.installDir)) {
                    epicListed[e] = true;
                    vlog::item("EpicScan", epicGames[e].displayName, vlog::Status::Ok,
                               "also found by the folder scan as \"" + bg.name +
                               "\" -- listed once, as the Epic game");
                    epicRow(bg, epicGames[e]);
                }
            if (isRemovedIn(removedSnapshot, bg)) continue;
            // The same test Play uses, so the card's EA mark means it will
            // launch through the EA app and not just that EA made it.
            EaGame ea;
            bg.isEa       = !bg.isRiot && bg.source != "Epic"
                            && read_ea_install(bg.installDir, ea);
            applyOverride(bg);
            internalGames.push_back(std::move(bg));
        }
        int riotCount = 0;
        for (size_t r = 0; r < riotGames.size(); ++r) {
            if (riotListed[r]) continue;
            const RiotGame &g = riotGames[r];
            // Filed as Local, like an EA install: the filters, playtime keys
            // and analytics need nothing new, and the card's mark says Riot.
            BridgeGame bg;
            bg.name       = g.title;
            bg.source     = "Local";
            bg.installDir = g.installDir;
            bg.gamePath   = g.clientExe; // what Play actually starts
            bg.isRiot     = true;
            if (isRemovedIn(removedSnapshot, bg)) continue;
            applyOverride(bg);
            internalGames.push_back(std::move(bg));
            ++riotCount;
        }

        int epicCount = 0;
        for (size_t e = 0; e < epicGames.size(); ++e) {
            if (epicListed[e]) continue;
            BridgeGame bg;
            epicRow(bg, epicGames[e]);
            if (isRemovedIn(removedSnapshot, bg)) continue;
            applyOverride(bg);
            internalGames.push_back(std::move(bg));
            ++epicCount;
        }

        // Switch games: the ROMs in the folders the emulators themselves list,
        // so a folder added in Eden or Ryujinx needs nothing here.
        vlog::phase("Switch games");
        int switchCount = 0;
        {
            const SwitchSettings switchSettings = load_switch_settings();
            for (const SwitchRomDir &dir : switch_rom_dirs(switchSettings))
                vlog::line("Switch", "game folder " + dir.path.u8string() + " (from " + dir.from +
                                         (dir.deep ? ", subfolders too)" : ")"));
            for (const SwitchRom &rom : collect_switch_roms(switchSettings)) {
                BridgeGame bg;
                bg.name          = rom.name;
                bg.source        = "Switch";
                bg.installDir    = rom.path;
                bg.gamePath      = rom.path;
                bg.switchTitleId = rom.titleId;
                if (isRemovedIn(removedSnapshot, bg)) continue;
                applyOverride(bg);
                internalGames.push_back(std::move(bg));
                ++switchCount;
            }
        }

        // 3DS games: the ROMs in the folders Azahar itself lists.
        vlog::phase("3DS games");
        int n3dsCount = 0;
        {
            const N3dsSettings n3dsSettings = load_n3ds_settings();
            for (const emu::RomDir &dir : n3ds_rom_dirs(n3dsSettings))
                vlog::line("3DS", "game folder " + dir.path.u8string() + " (from " + dir.from +
                                      (dir.deep ? ", subfolders too)" : ")"));
            for (const N3dsRom &rom : collect_n3ds_roms(n3dsSettings)) {
                BridgeGame bg;
                bg.name        = rom.name;
                bg.source      = "3DS";
                bg.installDir  = rom.path;
                bg.gamePath    = rom.path;
                bg.n3dsTitleId = rom.titleId;
                if (isRemovedIn(removedSnapshot, bg)) continue;
                applyOverride(bg);
                internalGames.push_back(std::move(bg));
                ++n3dsCount;
            }
        }

        // DS games: the ROMs in the folders melonDS, DeSmuME and RetroArch
        // point at, and the ones added in Settings. Each file is a game.
        vlog::phase("DS games");
        int dsCount = 0;
        {
            const DsSettings dsSettings = load_ds_settings();
            for (const emu::RomDir &dir : ds_rom_dirs(dsSettings))
                vlog::line("DS", "game folder " + dir.path.u8string() + " (from " + dir.from +
                                     (dir.deep ? ", subfolders too)" : ")"));
            for (const DsRom &rom : collect_ds_roms(dsSettings)) {
                BridgeGame bg;
                bg.name          = rom.name;
                bg.source        = "DS";
                bg.installDir    = rom.path;
                bg.gamePath      = rom.path;
                bg.dsGameCode    = rom.gameCode;
                bg.dsBannerTitle = rom.bannerTitle;
                if (isRemovedIn(removedSnapshot, bg)) continue;
                applyOverride(bg);
                internalGames.push_back(std::move(bg));
                ++dsCount;
            }
        }

        // PS2 games: the images in the folders PCSX2 and RetroArch point at,
        // and the ones added in Settings. Each image is a game.
        vlog::phase("PS2 games");
        int ps2Count = 0;
        {
            const Ps2Settings ps2Settings = load_ps2_settings();
            for (const emu::RomDir &dir : ps2_rom_dirs(ps2Settings))
                vlog::line("PS2", "game folder " + dir.path.u8string() + " (from " + dir.from +
                                      (dir.deep ? ", subfolders too)" : ")"));
            for (const Ps2Rom &rom : collect_ps2_roms(ps2Settings)) {
                BridgeGame bg;
                bg.name           = rom.name;
                bg.source         = "PS2";
                bg.installDir     = rom.path;
                bg.gamePath       = rom.path;
                bg.ps2Serial      = rom.serial;
                bg.ps2GameTitle   = !rom.title.empty() ? rom.title : rom.cacheTitle;
                bg.ps2GameTitleEn = rom.titleEn;
                vlog::line("PS2", rom.path.filename().u8string() + ": serial " +
                                      (rom.serial.empty() ? std::string("unknown") : rom.serial) +
                                      (bg.ps2GameTitle.empty() ? std::string()
                                                               : ", \"" + bg.ps2GameTitle + "\""));
                if (isRemovedIn(removedSnapshot, bg)) continue;
                applyOverride(bg);
                internalGames.push_back(std::move(bg));
                ++ps2Count;
            }
        }

        // PS1 games: the images in the folders DuckStation and RetroArch
        // point at, and the ones added in Settings. Each image is a game.
        vlog::phase("PS1 games");
        int ps1Count = 0;
        {
            const Ps1Settings ps1Settings = load_ps1_settings();
            for (const emu::RomDir &dir : ps1_rom_dirs(ps1Settings))
                vlog::line("PS1", "game folder " + dir.path.u8string() + " (from " + dir.from +
                                      (dir.deep ? ", subfolders too)" : ")"));
            for (const Ps1Rom &rom : collect_ps1_roms(ps1Settings)) {
                BridgeGame bg;
                bg.name           = rom.name;
                bg.source         = "PS1";
                bg.installDir     = rom.path;
                bg.gamePath       = rom.path;
                bg.ps1Serial      = rom.serial;
                bg.ps1GameTitle   = !rom.title.empty() ? rom.title : rom.cacheTitle;
                bg.ps1GameTitleOther = rom.titleOther;
                vlog::line("PS1", rom.path.filename().u8string() + ": serial " +
                                      (rom.serial.empty() ? std::string("unknown") : rom.serial) +
                                      (bg.ps1GameTitle.empty() ? std::string()
                                                               : ", \"" + bg.ps1GameTitle + "\""));
                if (isRemovedIn(removedSnapshot, bg)) continue;
                applyOverride(bg);
                internalGames.push_back(std::move(bg));
                ++ps1Count;
            }
        }

        // N64 games: the ROMs in the folders Gopher64 and RetroArch point
        // at, and the ones added in Settings. Each file is a game.
        vlog::phase("N64 games");
        int n64Count = 0;
        {
            const N64Settings n64Settings = load_n64_settings();
            for (const emu::RomDir &dir : n64_rom_dirs(n64Settings))
                vlog::line("N64", "game folder " + dir.path.u8string() + " (from " + dir.from +
                                      (dir.deep ? ", subfolders too)" : ")"));
            for (const N64Rom &rom : collect_n64_roms(n64Settings)) {
                BridgeGame bg;
                bg.name            = rom.name;
                bg.source          = "N64";
                bg.installDir      = rom.path;
                bg.gamePath        = rom.path;
                bg.n64InternalName = rom.internalName;
                bg.n64GameCode     = rom.gameCode;
                vlog::line("N64", rom.path.filename().u8string() + ": " +
                                      (rom.internalName.empty()
                                           ? std::string("header unreadable")
                                           : "\"" + rom.internalName + "\", code " +
                                                 (rom.gameCode.empty() ? std::string("unknown")
                                                                       : rom.gameCode)));
                if (isRemovedIn(removedSnapshot, bg)) continue;
                applyOverride(bg);
                internalGames.push_back(std::move(bg));
                ++n64Count;
            }
        }

        // NES games: the ROMs in the folders Mesen and RetroArch point at, and
        // the ones added in Settings. Each file is a game.
        vlog::phase("NES games");
        int nesCount = 0;
        {
            const NesSettings nesSettings = load_nes_settings();
            for (const emu::RomDir &dir : nes_rom_dirs(nesSettings))
                vlog::line("NES", "game folder " + dir.path.u8string() + " (from " + dir.from +
                                      (dir.deep ? ", subfolders too)" : ")"));
            for (const NesRom &rom : collect_nes_roms(nesSettings)) {
                BridgeGame bg;
                bg.name        = rom.name;
                bg.source      = "NES";
                bg.installDir  = rom.path;
                bg.gamePath    = rom.path;
                bg.nesGameCode = rom.gameCode;
                vlog::line("NES", rom.path.filename().u8string() + ": " +
                                      (rom.fds ? "disk" + (rom.gameCode.empty()
                                                               ? std::string()
                                                               : ", code " + rom.gameCode)
                                       : rom.mapper >= 0
                                           ? "cartridge, mapper " + std::to_string(rom.mapper)
                                           : std::string("header unreadable")));
                if (isRemovedIn(removedSnapshot, bg)) continue;
                applyOverride(bg);
                internalGames.push_back(std::move(bg));
                ++nesCount;
            }
        }

        // Atari 2600 games: the ROMs in the folders Stella and RetroArch point
        // at, and the ones added in Settings. Each file is a game.
        vlog::phase("Atari 2600 games");
        int a2600Count = 0;
        {
            const A2600Settings a2600Settings = load_a2600_settings();
            for (const emu::RomDir &dir : a2600_rom_dirs(a2600Settings))
                vlog::line("Atari 2600", "game folder " + dir.path.u8string() + " (from " +
                                             dir.from + (dir.deep ? ", subfolders too)" : ")"));
            std::vector<fs::path> severalInside;
            const std::vector<A2600Rom> roms = collect_a2600_roms(a2600Settings, &severalInside);
            for (const fs::path &zip : severalInside)
                vlog::line("Atari 2600", zip.filename().u8string() +
                                             ": holds more than one ROM -- left out");
            for (const A2600Rom &rom : roms) {
                BridgeGame bg;
                bg.name       = rom.name;
                bg.source     = "Atari 2600";
                bg.installDir = rom.path;
                bg.gamePath   = rom.path;
                vlog::line("Atari 2600", rom.path.filename().u8string() + ": " +
                                             std::to_string(rom.size / 1024) + " KB ROM" +
                                             (rom.inner.empty() ? std::string() : " in a zip"));
                if (isRemovedIn(removedSnapshot, bg)) continue;
                applyOverride(bg);
                internalGames.push_back(std::move(bg));
                ++a2600Count;
            }
        }

        // Atari 5200 games: the ROMs in the folders Altirra and RetroArch point
        // at, and the ones added in Settings. Each file is a game.
        vlog::phase("Atari 5200 games");
        int a5200Count = 0;
        {
            const A5200Settings a5200Settings = load_a5200_settings();
            for (const emu::RomDir &dir : a5200_rom_dirs(a5200Settings))
                vlog::line("Atari 5200", "game folder " + dir.path.u8string() + " (from " +
                                             dir.from + (dir.deep ? ", subfolders too)" : ")"));
            std::vector<fs::path> severalInside;
            const std::vector<A5200Rom> roms = collect_a5200_roms(a5200Settings, &severalInside);
            for (const fs::path &zip : severalInside)
                vlog::line("Atari 5200", zip.filename().u8string() +
                                             ": holds more than one ROM -- left out");
            for (const A5200Rom &rom : roms) {
                BridgeGame bg;
                bg.name       = rom.name;
                bg.source     = "Atari 5200";
                bg.installDir = rom.path;
                bg.gamePath   = rom.path;
                vlog::line("Atari 5200", rom.path.filename().u8string() + ": " +
                                             std::to_string(rom.size / 1024) + " KB ROM" +
                                             (rom.inner.empty() ? std::string() : " in a zip"));
                if (isRemovedIn(removedSnapshot, bg)) continue;
                applyOverride(bg);
                internalGames.push_back(std::move(bg));
                ++a5200Count;
            }
        }

        // Atari 7800 games: the ROMs in the folders RetroArch points at, and
        // the ones added in Settings. Each file or archive is a game.
        vlog::phase("Atari 7800 games");
        int a7800Count = 0;
        {
            const A7800Settings a7800Settings = load_a7800_settings();
            for (const emu::RomDir &dir : a7800_rom_dirs(a7800Settings))
                vlog::line("Atari 7800", "game folder " + dir.path.u8string() + " (from " +
                                             dir.from + (dir.deep ? ", subfolders too)" : ")"));
            std::vector<A7800LeftOut> leftOut;
            const std::vector<A7800Rom> roms = collect_a7800_roms(a7800Settings, &leftOut);
            for (const A7800LeftOut &archive : leftOut)
                vlog::line("Atari 7800", archive.path.filename().u8string() + ": " +
                                             archive.why + " -- left out");
            for (const A7800Rom &rom : roms) {
                BridgeGame bg;
                bg.name       = rom.name;
                bg.source     = "Atari 7800";
                bg.installDir = rom.path;
                bg.gamePath   = rom.path;
                vlog::line("Atari 7800", rom.path.filename().u8string() + ": " +
                                             std::to_string(rom.size / 1024) + " KB ROM" +
                                             (rom.inner.empty() ? std::string() : " in an archive"));
                if (isRemovedIn(removedSnapshot, bg)) continue;
                applyOverride(bg);
                internalGames.push_back(std::move(bg));
                ++a7800Count;
            }
        }

        // Atari Jaguar games: the cartridges and Jaguar CD images in the folders
        // BigPEmu and RetroArch point at, and the ones added in Settings. Each
        // file, archive or disc is a game.
        vlog::phase("Atari Jaguar games");
        int jaguarCount = 0;
        {
            const JaguarSettings jaguarSettings = load_jaguar_settings();
            for (const emu::RomDir &dir : jaguar_rom_dirs(jaguarSettings))
                vlog::line("Atari Jaguar", "game folder " + dir.path.u8string() + " (from " +
                                             dir.from + (dir.deep ? ", subfolders too)" : ")"));
            std::vector<JaguarLeftOut> leftOut;
            const std::vector<JaguarRom> roms = collect_jaguar_roms(jaguarSettings, &leftOut);
            for (const JaguarLeftOut &archive : leftOut)
                vlog::line("Atari Jaguar", archive.path.filename().u8string() + ": " +
                                             archive.why + " -- left out");
            for (const JaguarRom &rom : roms) {
                BridgeGame bg;
                bg.name       = rom.name;
                bg.source     = "Atari Jaguar";
                bg.installDir = rom.path;
                bg.gamePath   = rom.path;
                vlog::line("Atari Jaguar", rom.path.filename().u8string() + ": " +
                                             (rom.disc ? std::string("a Jaguar CD")
                                                       : std::to_string(rom.size / 1024) + " KB ROM") +
                                             (rom.inner.empty() ? "" : " in an archive") +
                                             (rom.note.empty() ? "" : " -- " + rom.note));
                if (isRemovedIn(removedSnapshot, bg)) continue;
                applyOverride(bg);
                internalGames.push_back(std::move(bg));
                ++jaguarCount;
            }
        }

        // Genesis, Sega 32X and Sega CD games: the ROMs and discs in the
        // folders RetroArch and ares point at, and the ones added in Settings.
        // What is in a file says which of the three it is.
        vlog::phase("Genesis, 32X and Sega CD games");
        std::map<SegaConsole, int> segaCounts;
        {
            const GenesisSettings genesisSettings = load_genesis_settings();
            for (const emu::RomDir &dir : genesis_rom_dirs(genesisSettings))
                vlog::line("Genesis", "game folder " + dir.path.u8string() + " (from " +
                                          dir.from + (dir.deep ? ", subfolders too)" : ")"));
            std::vector<GenesisLeftOut> leftOut;
            const std::vector<GenesisRom> roms = collect_genesis_roms(genesisSettings, &leftOut);
            for (const GenesisLeftOut &file : leftOut)
                vlog::line("Genesis", file.path.filename().u8string() + ": " + file.why +
                                          " -- left out");
            for (const GenesisRom &rom : roms) {
                BridgeGame bg;
                bg.name       = rom.name;
                bg.source     = sega_source(rom.console);
                bg.installDir = rom.path;
                bg.gamePath   = rom.path;
                vlog::line(bg.source, rom.path.filename().u8string() + ": " +
                                          (rom.console == SegaConsole::SegaCd
                                               ? std::string("disc")
                                               : std::to_string(rom.size / 1024) + " KB ROM") +
                                          (rom.inner.empty() ? "" : " in an archive") +
                                          (rom.note.empty() ? "" : " -- " + rom.note));
                if (isRemovedIn(removedSnapshot, bg)) continue;
                applyOverride(bg);
                internalGames.push_back(std::move(bg));
                ++segaCounts[rom.console];
            }
        }

        // Saturn games: the discs in the folders RetroArch and Ymir point at, and
        // the ones added in Settings. A game of several discs is one game.
        vlog::phase("Saturn games");
        int saturnCount = 0;
        {
            const SaturnSettings saturnSettings = load_saturn_settings();
            for (const emu::RomDir &dir : saturn_rom_dirs(saturnSettings))
                vlog::line("Saturn", "game folder " + dir.path.u8string() + " (from " +
                                         dir.from + (dir.deep ? ", subfolders too)" : ")"));
            std::vector<SaturnLeftOut> leftOut;
            const std::vector<SaturnRom> roms = collect_saturn_roms(saturnSettings, &leftOut);
            for (const SaturnLeftOut &file : leftOut)
                vlog::line("Saturn", file.path.filename().u8string() + ": " + file.why +
                                         " -- left out");
            for (const SaturnRom &rom : roms) {
                BridgeGame bg;
                bg.name       = rom.name;
                bg.source     = "Saturn";
                bg.installDir = rom.path;
                bg.gamePath   = rom.path;
                vlog::line("Saturn", rom.path.filename().u8string() + ": " +
                                         (rom.discs == 1 ? std::string("disc")
                                                         : std::to_string(rom.discs) + " discs") +
                                         (rom.note.empty() ? "" : " -- " + rom.note));
                if (isRemovedIn(removedSnapshot, bg)) continue;
                applyOverride(bg);
                internalGames.push_back(std::move(bg));
                ++saturnCount;
            }
        }

        // Dreamcast games: the discs in the folders Flycast and RetroArch point at,
        // and the ones added in Settings. A game of several discs is one game.
        vlog::phase("Dreamcast games");
        int dreamcastCount = 0;
        {
            const DreamcastSettings dreamcastSettings = load_dreamcast_settings();
            for (const emu::RomDir &dir : dreamcast_rom_dirs(dreamcastSettings))
                vlog::line("Dreamcast", "game folder " + dir.path.u8string() + " (from " +
                                         dir.from + (dir.deep ? ", subfolders too)" : ")"));
            std::vector<DreamcastLeftOut> leftOut;
            const std::vector<DreamcastRom> roms = collect_dreamcast_roms(dreamcastSettings, &leftOut);
            for (const DreamcastLeftOut &file : leftOut)
                vlog::line("Dreamcast", file.path.filename().u8string() + ": " + file.why +
                                         " -- left out");
            for (const DreamcastRom &rom : roms) {
                BridgeGame bg;
                bg.name       = rom.name;
                bg.source     = "Dreamcast";
                bg.installDir = rom.path;
                bg.gamePath   = rom.path;
                vlog::line("Dreamcast", rom.path.filename().u8string() + ": " +
                                         (rom.discs == 1 ? std::string("disc")
                                                         : std::to_string(rom.discs) + " discs") +
                                         (rom.note.empty() ? "" : " -- " + rom.note));
                if (isRemovedIn(removedSnapshot, bg)) continue;
                applyOverride(bg);
                internalGames.push_back(std::move(bg));
                ++dreamcastCount;
            }
        }

        // CD-i games: the discs in the folders openCDi and RetroArch point at,
        // and the ones added in Settings. A game of several discs is one game.
        vlog::phase("CD-i games");
        int cdiCount = 0;
        {
            const CdiSettings cdiSettings = load_cdi_settings();
            for (const emu::RomDir &dir : cdi_rom_dirs(cdiSettings))
                vlog::line("CD-i", "game folder " + dir.path.u8string() + " (from " +
                                         dir.from + (dir.deep ? ", subfolders too)" : ")"));
            std::vector<CdiLeftOut> leftOut;
            const std::vector<CdiRom> roms = collect_cdi_roms(cdiSettings, &leftOut);
            for (const CdiLeftOut &file : leftOut)
                vlog::line("CD-i", file.path.filename().u8string() + ": " + file.why +
                                         " -- left out");
            for (const CdiRom &rom : roms) {
                BridgeGame bg;
                bg.name       = rom.name;
                bg.source     = "CD-i";
                bg.installDir = rom.path;
                bg.gamePath   = rom.path;
                vlog::line("CD-i", rom.path.filename().u8string() + ": " +
                                         (rom.discs == 1 ? std::string("disc")
                                                         : std::to_string(rom.discs) + " discs") +
                                         (rom.note.empty() ? "" : " -- " + rom.note));
                if (isRemovedIn(removedSnapshot, bg)) continue;
                applyOverride(bg);
                internalGames.push_back(std::move(bg));
                ++cdiCount;
            }
        }

        // SNES games: the ROMs in the folders Snes9x, bsnes, Mesen and
        // RetroArch point at, and the ones added in Settings. Each file is a game.
        vlog::phase("SNES games");
        int snesCount = 0;
        {
            const SnesSettings snesSettings = load_snes_settings();
            for (const emu::RomDir &dir : snes_rom_dirs(snesSettings))
                vlog::line("SNES", "game folder " + dir.path.u8string() + " (from " + dir.from +
                                       (dir.deep ? ", subfolders too)" : ")"));
            for (const SnesRom &rom : collect_snes_roms(snesSettings)) {
                BridgeGame bg;
                bg.name             = rom.name;
                bg.source           = "SNES";
                bg.installDir       = rom.path;
                bg.gamePath         = rom.path;
                bg.snesInternalName = rom.internalName;
                vlog::line("SNES", rom.path.filename().u8string() + ": " +
                                       (rom.satellaview ? std::string("Satellaview download")
                                        : rom.internalName.empty()
                                            ? std::string("header unreadable")
                                            : "\"" + rom.internalName + "\""));
                if (isRemovedIn(removedSnapshot, bg)) continue;
                applyOverride(bg);
                internalGames.push_back(std::move(bg));
                ++snesCount;
            }
        }

        // Game Boy, GBC and GBA games: the ROMs in the folders mGBA, Mesen and
        // RetroArch point at, and the ones added in Settings. Each file is a
        // game, under "Game Boy" (GB, GBC) or "GBA".
        vlog::phase("Game Boy games");
        int gbCount = 0;
        int gbaCount = 0;
        {
            const GbSettings gbSettings = load_gb_settings();
            for (const emu::RomDir &dir : gb_rom_dirs(gbSettings))
                vlog::line("Game Boy", "game folder " + dir.path.u8string() + " (from " + dir.from +
                                           (dir.deep ? ", subfolders too)" : ")"));
            for (const GbRom &rom : collect_gb_roms(gbSettings)) {
                BridgeGame bg;
                bg.name           = rom.name;
                bg.source         = gb_model_source(rom.model);
                bg.installDir     = rom.path;
                bg.gamePath       = rom.path;
                bg.gbModel        = gb_model_name(rom.model);
                bg.gbInternalName = rom.internalName;
                vlog::line("Game Boy", rom.path.filename().u8string() + ": " + bg.gbModel + ", " +
                                           (rom.internalName.empty()
                                                ? std::string("header unreadable")
                                                : "\"" + rom.internalName + "\"" +
                                                      (rom.gameCode.empty() ? std::string()
                                                                            : " " + rom.gameCode)));
                if (isRemovedIn(removedSnapshot, bg)) continue;
                applyOverride(bg);
                internalGames.push_back(std::move(bg));
                if (rom.model == GbModel::GBA)
                    ++gbaCount;
                else
                    ++gbCount;
            }
        }

        // GameCube games: the discs in the folders Dolphin and RetroArch point
        // at, and the ones added in Settings. One game per id, however many
        // discs it has.
        vlog::phase("GameCube games");
        int gcCount = 0;
        {
            const GcSettings gcSettings = load_gc_settings();
            for (const emu::RomDir &dir : gc_rom_dirs(gcSettings))
                vlog::line("GameCube", "game folder " + dir.path.u8string() + " (from " + dir.from +
                                           (dir.deep ? ", subfolders too)" : ")"));
            for (const GcRom &rom : collect_gc_roms(gcSettings)) {
                BridgeGame bg;
                bg.name        = rom.name;
                bg.source      = "GameCube";
                bg.installDir  = rom.path;
                bg.gamePath    = rom.path;
                bg.gcGameId    = rom.gameId;
                bg.gcGameTitle = !rom.title.empty() ? rom.title : rom.internalName;
                vlog::line("GameCube", rom.path.filename().u8string() + ": game id " +
                                           (rom.gameId.empty() ? std::string("unknown") : rom.gameId) +
                                           (bg.gcGameTitle.empty() ? std::string()
                                                                   : ", \"" + bg.gcGameTitle + "\""));
                if (isRemovedIn(removedSnapshot, bg)) continue;
                applyOverride(bg);
                internalGames.push_back(std::move(bg));
                ++gcCount;
            }
        }

        // Wii games: the Wii discs in the folders Dolphin points at and the
        // ones added in Settings. One game per id.
        vlog::phase("Wii games");
        int wiiCount = 0;
        {
            const WiiSettings wiiSettings = load_wii_settings();
            for (const emu::RomDir &dir : wii_rom_dirs(wiiSettings))
                vlog::line("Wii", "game folder " + dir.path.u8string() + " (from " + dir.from +
                                      (dir.deep ? ", subfolders too)" : ")"));
            for (const WiiRom &rom : collect_wii_roms(wiiSettings)) {
                BridgeGame bg;
                bg.name         = rom.name;
                bg.source       = "Wii";
                bg.installDir   = rom.path;
                bg.gamePath     = rom.path;
                bg.wiiGameId    = rom.gameId;
                bg.wiiGameTitle = !rom.title.empty() ? rom.title : rom.internalName;
                vlog::line("Wii", rom.path.filename().u8string() + ": game id " +
                                      (rom.gameId.empty() ? std::string("unknown") : rom.gameId) +
                                      (bg.wiiGameTitle.empty() ? std::string()
                                                               : ", \"" + bg.wiiGameTitle + "\""));
                if (isRemovedIn(removedSnapshot, bg)) continue;
                applyOverride(bg);
                internalGames.push_back(std::move(bg));
                ++wiiCount;
            }
        }

        // Wii U games: the game folders, archives and images in the folders
        // Cemu points at and the ones added in Settings, and the games
        // installed to Cemu's storage. One game per title id.
        vlog::phase("Wii U games");
        int wiiuCount = 0;
        {
            const WiiUSettings wiiuSettings = load_wiiu_settings();
            for (const emu::RomDir &dir : wiiu_rom_dirs(wiiuSettings))
                vlog::line("Wii U", "game folder " + dir.path.u8string() + " (from " + dir.from +
                                        (dir.deep ? ", subfolders too)" : ")"));
            for (const WiiURom &rom : collect_wiiu_roms(wiiuSettings)) {
                BridgeGame bg;
                bg.name        = rom.name;
                bg.source      = "Wii U";
                bg.installDir  = rom.path;
                bg.gamePath    = rom.path;
                bg.wiiuTitleId = rom.titleId;
                bg.wiiuTitle   = rom.title;
                vlog::line("Wii U", rom.path.u8string() + ": title id " +
                                        (rom.titleId.empty() ? std::string("unknown") : rom.titleId) +
                                        (rom.title.empty() ? std::string()
                                                           : ", \"" + rom.title + "\"") +
                                        ", boots " + rom.boot.filename().u8string());
                if (isRemovedIn(removedSnapshot, bg)) continue;
                applyOverride(bg);
                internalGames.push_back(std::move(bg));
                ++wiiuCount;
            }
        }

        // Xbox games: the XISO images in xemu's games_dir and the folders
        // added in Settings, one per title id. A Redump image is left out:
        // xemu cannot boot one.
        vlog::phase("Xbox games");
        int xboxCount = 0;
        {
            const XboxSettings xboxSettings = load_xbox_settings();
            for (const emu::RomDir &dir : xbox_rom_dirs(xboxSettings))
                vlog::line("Xbox", "game folder " + dir.path.u8string() + " (from " + dir.from +
                                       (dir.deep ? ", subfolders too)" : ")"));
            std::vector<fs::path> redumpOnly;
            for (const XboxRom &rom : collect_xbox_roms(xboxSettings, &redumpOnly)) {
                BridgeGame bg;
                bg.name          = rom.name;
                bg.source        = "Xbox";
                bg.installDir    = rom.path;
                bg.gamePath      = rom.path;
                bg.xboxTitleId   = rom.titleId;
                bg.xboxGameTitle = rom.titleName;
                vlog::line("Xbox", rom.path.filename().u8string() + ": title id " +
                                       (rom.titleId.empty() ? std::string("unknown") : rom.titleId) +
                                       (rom.titleName.empty() ? std::string()
                                                              : ", \"" + rom.titleName + "\""));
                if (isRemovedIn(removedSnapshot, bg)) continue;
                applyOverride(bg);
                internalGames.push_back(std::move(bg));
                ++xboxCount;
            }
            for (const fs::path &p : redumpOnly)
                vlog::line("Xbox", p.filename().u8string() + ": a Redump image, which xemu cannot "
                                   "boot -- left out; convert it to an XISO with extract-xiso");
        }

        // Xbox 360 games: disc images, extracted default.xex and GOD/Arcade
        // packages in Xenia Manager's and Xenia's folders and the ones added in
        // Settings, one per title id.
        vlog::phase("Xbox 360 games");
        int x360Count = 0;
        {
            const Xbox360Settings x360Settings = load_xbox360_settings();
            for (const emu::RomDir &dir : xbox360_rom_dirs(x360Settings))
                vlog::line("Xbox 360", "game folder " + dir.path.u8string() + " (from " + dir.from +
                                           (dir.deep ? ", subfolders too)" : ")"));
            // Which games Xenia Manager lists already, for the log.
            std::set<std::wstring> managed;
            std::set<std::string> managedIds;
            if (x360Settings.emulator)
                for (const XeniaManagerGame &g :
                     read_xenia_manager_games(x360Settings.emulator->manager)) {
                    managed.insert(emu::tidy_rom(g.path));
                    managedIds.insert(g.gameId);
                }
            for (const Xbox360Rom &rom : collect_xbox360_roms(x360Settings)) {
                BridgeGame bg;
                bg.name          = rom.name;
                bg.source        = "Xbox 360";
                bg.installDir    = rom.path;
                bg.gamePath      = rom.path;
                bg.x360TitleId   = rom.titleId;
                bg.x360GameTitle = rom.titleName;
                bg.x360AltNames  = rom.altNames;
                const char *kind = rom.kind == X360Kind::Package ? "package"
                                 : rom.kind == X360Kind::Xex     ? "extracted game"
                                                                 : "disc image";
                std::string route;
                if (x360Settings.emulator && !x360Settings.emulator->manager.empty())
                    route = managed.count(emu::tidy_rom(rom.path)) ||
                                    (!rom.titleId.empty() && managedIds.count(rom.titleId))
                                ? "in Xenia Manager's list"
                                : "added to Xenia Manager's list on first PLAY";
                vlog::line("Xbox 360", rom.path.filename().u8string() + " (" + kind + "): title id " +
                                           (rom.titleId.empty() ? std::string("unknown") : rom.titleId) +
                                           (rom.titleName.empty() ? std::string()
                                                                  : ", \"" + rom.titleName + "\"") +
                                           (route.empty() ? std::string() : " -- " + route));
                if (isRemovedIn(removedSnapshot, bg)) continue;
                applyOverride(bg);
                internalGames.push_back(std::move(bg));
                ++x360Count;
            }
        }

        // PS3 games: RPCS3's own list, disc folders and images in its games
        // folder and the ones added in Settings, and the games installed to
        // its hard drive, one per serial.
        vlog::phase("PS3 games");
        int ps3Count = 0;
        {
            const Ps3Settings ps3Settings = load_ps3_settings();
            if (ps3Settings.emulator)
                vlog::line("PS3", "RPCS3 " + ps3Settings.emulator->version + " -- " +
                                      ps3Settings.emulator->exe.u8string() +
                                      " (its game list and dev_hdd0)");
            for (const emu::RomDir &dir : ps3_rom_dirs(ps3Settings))
                vlog::line("PS3", "game folder " + dir.path.u8string() + " (from " + dir.from +
                                      (dir.deep ? ", subfolders too)" : ")"));
            for (const Ps3Rom &rom : collect_ps3_roms(ps3Settings)) {
                BridgeGame bg;
                bg.name       = rom.name;
                bg.source     = "PS3";
                bg.installDir = rom.path;
                bg.gamePath   = rom.path;
                bg.ps3Serial  = rom.serial;
                bg.ps3Title   = rom.title;
                const char *kind = rom.kind == Ps3Kind::Iso ? "disc image"
                                 : rom.kind == Ps3Kind::Hdd ? "installed game"
                                                            : "disc folder";
                vlog::line("PS3", rom.path.u8string() + " (" + kind + "): " + rom.serial +
                                      (rom.title.empty() ? std::string()
                                                         : ", \"" + rom.title + "\""));
                if (isRemovedIn(removedSnapshot, bg)) continue;
                applyOverride(bg);
                internalGames.push_back(std::move(bg));
                ++ps3Count;
            }
        }

        // PS4 games: the folders in shadPS4's own game folders and the ones
        // added in Settings, once per title id.
        vlog::phase("PS4 games");
        int ps4Count = 0;
        {
            const Ps4Settings ps4Settings = load_ps4_settings();
            if (ps4Settings.emulator) {
                const std::optional<Ps4Core> core = resolve_ps4_core(*ps4Settings.emulator);
                vlog::line("PS4", (core ? "shadPS4 " + core->version + " -- " + core->exe.u8string()
                                        : "no shadPS4 to start in " +
                                              ps4Settings.emulator->exe.u8string()) +
                                      " (its data in " + ps4_user_dir(ps4Settings).u8string() + ")");
            }
            for (const emu::RomDir &dir : ps4_rom_dirs(ps4Settings))
                vlog::line("PS4", "game folder " + dir.path.u8string() + " (from " + dir.from +
                                      (dir.deep ? ", subfolders too)" : ")"));
            for (const Ps4Rom &rom : collect_ps4_roms(ps4Settings)) {
                BridgeGame bg;
                bg.name       = rom.name;
                bg.source     = "PS4";
                bg.installDir = rom.path;
                bg.gamePath   = rom.path;
                bg.ps4TitleId = rom.titleId;
                vlog::line("PS4", rom.path.u8string() + ": " + rom.titleId + ", \"" + rom.name +
                                      "\"");
                if (isRemovedIn(removedSnapshot, bg)) continue;
                applyOverride(bg);
                internalGames.push_back(std::move(bg));
                ++ps4Count;
            }
        }

        // PS Vita games: the ones installed in Vita3K, once per title id.
        vlog::phase("PS Vita games");
        int vitaCount = 0;
        {
            const VitaSettings vitaSettings = load_vita_settings();
            if (vitaSettings.emulator)
                vlog::line("PS Vita", "Vita3K " + vitaSettings.emulator->version + " -- " +
                                          vitaSettings.emulator->exe.u8string() +
                                          " (games installed in " +
                                          vita_storage_dir(vitaSettings).u8string() + ")");
            for (const VitaRom &rom : collect_vita_roms(vitaSettings)) {
                BridgeGame bg;
                bg.name           = rom.name;
                bg.source         = "PS Vita";
                bg.installDir     = rom.path;
                bg.gamePath       = rom.path;
                bg.vitaTitleId    = rom.titleId;
                bg.vitaShortTitle = rom.shortTitle;
                vlog::line("PS Vita", rom.path.u8string() + ": " + rom.titleId + ", \"" +
                                          rom.name + "\"");
                if (isRemovedIn(removedSnapshot, bg)) continue;
                applyOverride(bg);
                internalGames.push_back(std::move(bg));
                ++vitaCount;
            }
        }

        // PSP games: the images and .pbp files in the folders PPSSPP and
        // RetroArch point at and the ones added in Settings, and the games
        // installed on PPSSPP's memory stick, once per serial.
        vlog::phase("PSP games");
        int pspCount = 0;
        {
            const PspSettings pspSettings = load_psp_settings();
            for (const fs::path &memstick : psp_memsticks(pspSettings))
                vlog::line("PSP", "PPSSPP memory stick " + memstick.u8string());
            for (const emu::RomDir &dir : psp_rom_dirs(pspSettings))
                vlog::line("PSP", "game folder " + dir.path.u8string() + " (from " + dir.from +
                                      (dir.deep ? ", subfolders too)" : ")"));
            for (const PspRom &rom : collect_psp_roms(pspSettings)) {
                BridgeGame bg;
                bg.name       = rom.name;
                bg.source     = "PSP";
                bg.installDir = rom.path;
                bg.gamePath   = rom.path;
                bg.pspSerial  = rom.serial;
                bg.pspTitle   = rom.title;
                vlog::line("PSP", rom.path.u8string() +
                                      (rom.kind == PspRomKind::Installed ? " (installed): "
                                                                         : ": ") +
                                      (rom.serial.empty() ? std::string("serial unknown")
                                                          : rom.serial) +
                                      (rom.title.empty() ? std::string()
                                                         : ", \"" + rom.title + "\""));
                if (isRemovedIn(removedSnapshot, bg)) continue;
                applyOverride(bg);
                internalGames.push_back(std::move(bg));
                ++pspCount;
            }
        }

        const int total = static_cast<int>(internalGames.size());
        vlog::line("Scan", std::to_string(steamGames.size()) + " Steam + " +
                           std::to_string(localEntries.size()) + " local + " +
                           std::to_string(riotCount) + " Riot + " +
                           std::to_string(epicCount) + " Epic + " +
                           std::to_string(switchCount) + " Switch + " +
                           std::to_string(n3dsCount) + " 3DS + " +
                           std::to_string(dsCount) + " DS + " +
                           std::to_string(ps1Count) + " PS1 + " +
                           std::to_string(ps2Count) + " PS2 + " +
                           std::to_string(n64Count) + " N64 + " +
                           std::to_string(nesCount) + " NES + " +
                           std::to_string(snesCount) + " SNES + " +
                           std::to_string(a2600Count) + " Atari 2600 + " +
                           std::to_string(a5200Count) + " Atari 5200 + " +
                           std::to_string(a7800Count) + " Atari 7800 + " +
                           std::to_string(jaguarCount) + " Atari Jaguar + " +
                           std::to_string(segaCounts[SegaConsole::Genesis]) + " Genesis + " +
                           std::to_string(segaCounts[SegaConsole::Sega32x]) + " Sega 32X + " +
                           std::to_string(segaCounts[SegaConsole::SegaCd]) + " Sega CD + " +
                           std::to_string(saturnCount) + " Saturn + " +
                           std::to_string(dreamcastCount) + " Dreamcast + " +
                           std::to_string(cdiCount) + " CD-i + " +
                           std::to_string(gbCount) + " Game Boy + " +
                           std::to_string(gbaCount) + " GBA + " +
                           std::to_string(gcCount) + " GameCube + " +
                           std::to_string(wiiCount) + " Wii + " +
                           std::to_string(wiiuCount) + " Wii U + " +
                           std::to_string(xboxCount) + " Xbox + " +
                           std::to_string(x360Count) + " Xbox 360 + " +
                           std::to_string(ps3Count) + " PS3 + " +
                           std::to_string(ps4Count) + " PS4 + " +
                           std::to_string(pspCount) + " PSP + " +
                           std::to_string(vitaCount) + " PS Vita = " +
                           std::to_string(total) + " games");

        // Publish now. From here the library is on screen and usable; the two
        // passes below only enrich rows that already exist.
        recordInstalledGames(internalGames);
        {
            QVariantList list;
            list.reserve(total);
            for (const BridgeGame &bg : internalGames)
                list << buildGameMap(bg);

            QMetaObject::invokeMethod(this, [this, list, internalGames]() mutable {
                m_libraryResolved = false;
                m_internalGames = internalGames;
                m_gameList      = list;
                invalidateGameIndex();
                updateWatchRunning();
                // Steam totals are already on these rows, so a game played
                // outside Vortex enters the ledger here -- before the details
                // pass has had a chance to rename anything.
                syncPlayedLedger();
                emit gameListChanged();
                emit favoritesChanged();
                // The installed set is known from here on, so the cached owned
                // list can be narrowed against it without waiting out pass 2.
                rebuildOwnedSteamGames();
                rebuildOwnedEpicGames();
            }, Qt::QueuedConnection);
        }

        // --- Pass 2: IGDB resolution and metadata -------------------------
        reportScanProgress("Fetching details", 0, total);
        vlog::phase("Game details (IGDB)", total);

        // What a PLAY pressed during this scan files a new game under.
        std::vector<std::string> scanKeys;
        scanKeys.reserve(internalGames.size());
        for (const BridgeGame &bg : internalGames)
            scanKeys.push_back(makePtKey(bg));

        for (int i = 0; i < total; ++i) {
            BridgeGame &bg = internalGames[i];
            resolveIgdb(bg);
            updateGameRow(i, bg);
            reportScanProgress("Fetching details", i + 1, total);
        }

        // --- Playtime keys that moved ---------------------------------------
        // A game that resolves to a different IGDB id than last scan -- a bad
        // igdb_cache.txt entry corrected, or IGDB itself re-matching the title
        // -- has a new playtime key, and everything it played is still filed
        // under the old one. renameGame() moves it for a rename; this is the
        // same move for every other way the id can change.
        //
        // Before both imports below, which key off the new id: left until after,
        // the Steam import would seed an empty new key with Steam's whole
        // total, and the rekey would then add the old row's hours on top.
        //
        // Only when the old key was this game's alone. If another installed
        // game still resolves to it, or two folders shared it last time, the
        // hours there are not separable and moving them would take someone
        // else's play.
        {
            const QHash<QString, long long> previous = readPreviousIgdbIds(baseDir);
            QHash<long long, int> holders;
            for (const long long id : previous)
                ++holders[id];
            QSet<QString> liveKeys;
            for (const BridgeGame &bg : internalGames)
                liveKeys.insert(QString::fromStdString(makePtKey(bg)));

            QStringList movedFrom;
            for (const BridgeGame &bg : internalGames) {
                if (bg.igdb_id <= 0) continue;
                const auto was = previous.constFind(overrideKey(bg.installDir));
                if (was == previous.constEnd() || *was <= 0 || *was == bg.igdb_id)
                    continue;

                const std::string oldKey = "igdb_" + std::to_string(*was);
                const std::string newKey = makePtKey(bg);
                if (holders.value(*was) > 1
                    || liveKeys.contains(QString::fromStdString(oldKey))) {
                    vlog::line("Scan", bg.name + ": IGDB id " + std::to_string(*was) +
                                       " -> " + std::to_string(bg.igdb_id) +
                                       ", playtime left on " + oldKey +
                                       " (shared with another game)");
                    continue;
                }

                // The watch first: a session closing between the two lands on
                // the new key either way.
                m_watch->rekey(bg.installDir, newKey, bg.name);
                if (rekey_play_stats(oldKey, newKey, bg.name))
                    vlog::line("Scan", bg.name + ": IGDB id " + std::to_string(*was) +
                                       " -> " + std::to_string(bg.igdb_id) +
                                       ", playtime moved " + oldKey + " -> " + newKey);
                movedFrom << QString::fromStdString(oldKey);
            }

            // An Epic game Vortex listed as a plain local folder before Epic
            // support existed, with no IGDB match: its hours sit under the
            // folder-name key. Moved once to the epic_ key it has now.
            for (const BridgeGame &bg : internalGames) {
                if (bg.source != "Epic" || bg.igdb_id > 0 || !bg.customName.empty())
                    continue;
                const std::string newKey = makePtKey(bg);
                for (const std::string &name :
                     { bg.installDir.filename().u8string(), bg.scannedName }) {
                    if (name.empty()) continue;
                    const std::string oldKey = "local_" + make_canonical(name);
                    if (oldKey == newKey || liveKeys.contains(QString::fromStdString(oldKey))
                        || get_play_stat(oldKey).seconds <= 0)
                        continue;
                    m_watch->rekey(bg.installDir, newKey, bg.name);
                    if (rekey_play_stats(oldKey, newKey, bg.name)) {
                        vlog::item("EpicScan", bg.name, vlog::Status::Ok,
                                   "playtime moved " + oldKey + " -> " + newKey);
                        movedFrom << QString::fromStdString(oldKey);
                    }
                    break;
                }
            }

            // A new game played, and closed, before this point.
            movedFrom << moveScanPlaytime(internalGames, scanKeys, false);

            // Queued ahead of the delivery below, whose syncPlayedLedger()
            // then writes each game's row under its new key.
            if (!movedFrom.isEmpty()) {
                QMetaObject::invokeMethod(this, [this, movedFrom]() {
                    for (const QString &key : movedFrom)
                        dropPlayedKey(key);
                }, Qt::QueuedConnection);
            }
        }

        // --- Steam baseline import ----------------------------------------
        // Take Steam's lifetime total for any game Vortex has not accounted for
        // yet, so a library that was played for years before the launcher
        // existed does not read as never played.
        //
        // This has to sit AFTER pass 2. A Steam game that IGDB resolved is
        // filed under "igdb_<id>", and importing under the "steam_<appid>" key
        // it carried before resolution would strand the hours under a key
        // record_play_session() never writes to.
        //
        // It also runs whatever the "use Steam's own playtime" setting says.
        // Skipping it while that setting is on would let the first session
        // recorded in that mode create the row, closing the import window for
        // good -- and turning the setting off afterwards would then show a
        // total with every pre-Vortex hour missing.
        //
        // A no-op once a game has a baseline, so this is one stats read per
        // Steam game per scan and cannot double count.
        for (const BridgeGame &bg : internalGames) {
            if (bg.source != "Steam" || bg.appid <= 0) continue;
            if (import_steam_baseline(makePtKey(bg), bg.name,
                                      get_steam_playtime_seconds(bg.appid)))
                vlog::line("Scan", "imported Steam playtime for " + bg.name);
        }

        // --- PrismLauncher history import ---------------------------------
        // Vortex follows Minecraft only from the first time it launches Prism;
        // everything before that is in Prism's own records. Taken once, the
        // first time the install is seen, and never again: from then on the
        // launcher tracking is the record, and re-reading Prism would count
        // every Vortex session a second time.
        //
        // Real sessions come first -- Minecraft keeps one log per launch, and
        // their spans reproduce Prism's totals to the second -- so the
        // recommender gets dates to weight, not one lump. Whatever Prism
        // counts beyond the surviving logs becomes the baseline, the same as
        // a Steam import.
        //
        // After pass 2 for the same reason as the Steam import: the key must
        // be the IGDB one record_play_session() writes under.
        for (const BridgeGame &bg : internalGames) {
            if (bg.source != "Local" || bg.installDir.empty()) continue;
            std::error_code ec;
            if (!fs::exists(bg.installDir / "prismlauncher.exe", ec)) continue;

            const std::string key = makePtKey(bg);
            if (key.empty() || launcher_history_imported(key) || play_run_open(key)) continue;

            QString details, output;
            const fs::path script = analyticsDir(m_baseDir) / "prism_history.py";
            if (!runPythonScript(script, &details, &output,
                                 QStringList{ QString::fromStdString(bg.installDir.string()) },
                                 60000)) {
                // Not marked, so the next scan tries again -- a missing
                // interpreter or an absent data folder is not "nothing to import".
                vlog::item("Scan", bg.name + " (PrismLauncher history)",
                           vlog::Status::Fail,
                           details.isEmpty() ? "no output" : details.trimmed().toStdString());
                continue;
            }

            long long prismTotal = 0;
            std::vector<std::pair<std::time_t, std::time_t>> found;
            for (const QString &line : output.split('\n', Qt::SkipEmptyParts)) {
                const QStringList parts = line.trimmed().split(' ', Qt::SkipEmptyParts);
                if (parts.size() >= 2 && parts[0] == "TOTAL")
                    prismTotal = parts[1].toLongLong();
                else if (parts.size() >= 3 && parts[0] == "SESSION")
                    found.emplace_back(static_cast<std::time_t>(parts[1].toLongLong()),
                                       static_cast<std::time_t>(parts[2].toLongLong()));
            }

            // A session Vortex already recorded is its own; the log's copy of
            // it would only count it twice.
            const auto existing = recorded_sessions(key);
            int imported = 0;
            long long loggedSeconds = 0;
            for (const auto &[start, end] : found) {
                const bool overlaps = std::any_of(
                    existing.begin(), existing.end(), [&](const auto &s) {
                        return start < s.second && s.first < end;
                    });
                if (overlaps || end <= start) continue;
                record_play_session(key, bg.name, start, end, 0);
                loggedSeconds += static_cast<long long>(end - start);
                ++imported;
            }

            // The "row exists, baseline 0" branch: Prism's total beyond what
            // is now recorded is play no surviving log accounts for. Launcher-
            // neutral despite the name -- it only compares two totals.
            const long long before = get_play_stat(key).seconds;
            import_steam_baseline(key, bg.name, prismTotal);
            const long long unlogged = get_play_stat(key).seconds - before;

            mark_launcher_history_imported(key, "prism");
            vlog::line("Scan", "imported " + bg.name + " history from PrismLauncher: " +
                               std::to_string(imported) + " sessions (" +
                               vlog::duration(loggedSeconds) + ") from game logs" +
                               (unlogged > 0 ? " + " + vlog::duration(unlogged) +
                                               " with no log"
                                             : std::string()) +
                               " -- total " + vlog::duration(get_play_stat(key).seconds) +
                               "; Vortex tracks it from here");
        }

        // --- Switch emulator playtime import -------------------------------
        // Every emulator counts its own hours per game. A Switch game's first
        // scan takes all of them, added up, as its history before Vortex --
        // once: after that Vortex's own sessions are the record, and reading
        // the emulators again would count each of those a second time.
        //
        // Only what the emulators counted beyond Vortex's own sessions lands
        // (import_steam_baseline), since they count those too. After pass 2
        // for the same reason as the Steam import: the key has to be the one
        // record_play_session() writes under.
        {
            std::map<std::string, SwitchPlaytime> switchHours;
            bool switchHoursRead = false;
            for (const BridgeGame &bg : internalGames) {
                if (bg.source != "Switch" || bg.switchTitleId.empty()) continue;
                const std::string key = makePtKey(bg);
                if (launcher_history_imported(key) || play_run_open(key)) continue;

                // Mid-run, the emulator's figure already holds part of a
                // session Vortex is about to record: the next scan takes it.
                SwitchGameRef ref;
                ref.titleId = bg.switchTitleId;
                ref.names   = { bg.name, bg.scannedName,
                                switch_clean_name(bg.gamePath.stem().u8string()) };
                ref.rom     = bg.gamePath;
                if (is_switch_game_running(ref)) {
                    vlog::line("Scan", bg.name + ": running -- emulator playtime is imported "
                                       "on the next scan");
                    continue;
                }

                if (!switchHoursRead) {
                    switchHours     = read_switch_playtimes(load_switch_settings());
                    switchHoursRead = true;
                }
                const auto found = switchHours.find(bg.switchTitleId);
                const long long before = get_play_stat(key).seconds;
                if (found != switchHours.end())
                    import_steam_baseline(key, bg.name, found->second.seconds);
                mark_launcher_history_imported(key, "switch");

                std::string from;
                if (found != switchHours.end())
                    for (const auto &e : found->second.byEmulator)
                        from += (from.empty() ? "" : ", ") + e.first + " " +
                                vlog::duration(e.second);
                const long long added = get_play_stat(key).seconds - before;
                vlog::line("Scan", bg.name + ": emulator playtime " +
                                   (from.empty() ? std::string("none found")
                                                 : from + " = " +
                                                       vlog::duration(found->second.seconds)) +
                                   (added > 0 ? " -- imported " + vlog::duration(added) +
                                                    " beyond what Vortex recorded"
                                              : std::string(" -- nothing beyond what Vortex "
                                                            "recorded")) +
                                   "; Vortex tracks it from here");
            }
        }

        // --- Azahar playtime import ----------------------------------------
        // The same, once per 3DS game, from Azahar's own play_time.bin.
        {
            std::map<std::string, long long> n3dsHours;
            bool n3dsHoursRead = false;
            for (const BridgeGame &bg : internalGames) {
                if (bg.source != "3DS" || bg.n3dsTitleId.empty()) continue;
                const std::string key = makePtKey(bg);
                if (launcher_history_imported(key) || play_run_open(key)) continue;

                if (is_n3ds_game_running(n3dsRefOf(bg))) {
                    vlog::line("Scan", bg.name + ": running -- Azahar playtime is imported "
                                       "on the next scan");
                    continue;
                }

                if (!n3dsHoursRead) {
                    n3dsHours     = read_n3ds_playtimes(load_n3ds_settings());
                    n3dsHoursRead = true;
                }
                const auto found = n3dsHours.find(bg.n3dsTitleId);
                const long long before = get_play_stat(key).seconds;
                if (found != n3dsHours.end())
                    import_steam_baseline(key, bg.name, found->second);
                mark_launcher_history_imported(key, "3ds");

                const long long added = get_play_stat(key).seconds - before;
                vlog::line("Scan", bg.name + ": Azahar playtime " +
                                   (found == n3dsHours.end()
                                        ? std::string("none found")
                                        : vlog::duration(found->second)) +
                                   (added > 0 ? " -- imported " + vlog::duration(added) +
                                                    " beyond what Vortex recorded"
                                              : std::string(" -- nothing beyond what Vortex "
                                                            "recorded")) +
                                   "; Vortex tracks it from here");
            }
        }

        // --- RetroArch playtime import (DS) --------------------------------
        // The same, once per DS game, from RetroArch's runtime logs -- the only
        // DS emulator that counts. They are filed by the ROM's file name.
        // With no RetroArch to read yet the import waits: someone on melonDS
        // who sets RetroArch up later still gets its hours, less Vortex's own.
        {
            std::map<std::string, DsPlaytime> dsHours;
            bool dsHoursRead = false;
            bool dsReadable  = false;
            for (const BridgeGame &bg : internalGames) {
                if (bg.source != "DS" || bg.gamePath.empty()) continue;
                const std::string key = makePtKey(bg);
                if (launcher_history_imported(key) || play_run_open(key)) continue;

                if (is_ds_game_running(dsRefOf(bg))) {
                    vlog::line("Scan", bg.name + ": running -- RetroArch playtime is imported "
                                       "on the next scan");
                    continue;
                }

                if (!dsHoursRead) {
                    const DsSettings settings = load_ds_settings();
                    dsHours     = read_ds_playtimes(settings);
                    dsReadable  = ds_playtimes_readable(settings);
                    dsHoursRead = true;
                }
                const auto found = dsHours.find(ds_playtime_key(bg.gamePath));
                if (found == dsHours.end() && !dsReadable) continue;
                const long long before = get_play_stat(key).seconds;
                if (found != dsHours.end())
                    import_steam_baseline(key, bg.name, found->second.seconds);
                mark_launcher_history_imported(key, "ds");

                std::string from;
                if (found != dsHours.end())
                    for (const auto &e : found->second.byEmulator)
                        from += (from.empty() ? "" : ", ") + e.first + " " +
                                vlog::duration(e.second);
                const long long added = get_play_stat(key).seconds - before;
                vlog::line("Scan", bg.name + ": emulator playtime " +
                                   (from.empty() ? std::string("none found")
                                                 : from + " = " +
                                                       vlog::duration(found->second.seconds)) +
                                   (added > 0 ? " -- imported " + vlog::duration(added) +
                                                    " beyond what Vortex recorded"
                                              : std::string(" -- nothing beyond what Vortex "
                                                            "recorded")) +
                                   "; Vortex tracks it from here");
            }
        }

        // --- RPCS3 playtime import (PS3) ------------------------------------
        // The same, once per PS3 game: RPCS3's persistent_settings.dat,
        // filed by serial. With no file to read yet the import waits.
        {
            std::map<std::string, long long> ps3Hours;
            bool ps3HoursRead = false;
            bool ps3Readable  = false;
            for (const BridgeGame &bg : internalGames) {
                if (bg.source != "PS3" || bg.ps3Serial.empty()) continue;
                const std::string key = makePtKey(bg);
                if (launcher_history_imported(key) || play_run_open(key)) continue;

                if (is_ps3_game_running(ps3RefOf(bg))) {
                    vlog::line("Scan", bg.name + ": running -- emulator playtime is imported "
                                       "on the next scan");
                    continue;
                }

                if (!ps3HoursRead) {
                    const Ps3Settings settings = load_ps3_settings();
                    ps3Hours     = read_ps3_playtimes(settings);
                    ps3Readable  = ps3_playtimes_readable(settings);
                    ps3HoursRead = true;
                }
                const auto found = ps3Hours.find(bg.ps3Serial);
                if (found == ps3Hours.end() && !ps3Readable) continue;
                const long long before = get_play_stat(key).seconds;
                if (found != ps3Hours.end())
                    import_steam_baseline(key, bg.name, found->second);
                mark_launcher_history_imported(key, "ps3");

                const long long added = get_play_stat(key).seconds - before;
                vlog::line("Scan", bg.name + ": emulator playtime " +
                                   (found == ps3Hours.end()
                                        ? std::string("none found")
                                        : "RPCS3 " + vlog::duration(found->second)) +
                                   (added > 0 ? " -- imported " + vlog::duration(added) +
                                                    " beyond what Vortex recorded"
                                              : std::string(" -- nothing beyond what Vortex "
                                                            "recorded")) +
                                   "; Vortex tracks it from here");
            }
        }

        // --- Vita3K playtime import (PS Vita) -------------------------------
        // The same, once per PS Vita game: Vita3K's time.xml, filed by title
        // id. With no file to read yet the import waits.
        {
            std::map<std::string, long long> vitaHours;
            bool vitaHoursRead = false;
            bool vitaReadable  = false;
            for (const BridgeGame &bg : internalGames) {
                if (bg.source != "PS Vita" || bg.vitaTitleId.empty()) continue;
                const std::string key = makePtKey(bg);
                if (launcher_history_imported(key) || play_run_open(key)) continue;

                if (is_vita_game_running(vitaRefOf(bg))) {
                    vlog::line("Scan", bg.name + ": running -- emulator playtime is imported "
                                       "on the next scan");
                    continue;
                }

                if (!vitaHoursRead) {
                    const VitaSettings settings = load_vita_settings();
                    vitaHours     = read_vita_playtimes(settings);
                    vitaReadable  = vita_playtimes_readable(settings);
                    vitaHoursRead = true;
                }
                const auto found = vitaHours.find(bg.vitaTitleId);
                if (found == vitaHours.end() && !vitaReadable) continue;
                const long long before = get_play_stat(key).seconds;
                if (found != vitaHours.end())
                    import_steam_baseline(key, bg.name, found->second);
                mark_launcher_history_imported(key, "vita");

                const long long added = get_play_stat(key).seconds - before;
                vlog::line("Scan", bg.name + ": emulator playtime " +
                                   (found == vitaHours.end()
                                        ? std::string("none found")
                                        : "Vita3K " + vlog::duration(found->second)) +
                                   (added > 0 ? " -- imported " + vlog::duration(added) +
                                                    " beyond what Vortex recorded"
                                              : std::string(" -- nothing beyond what Vortex "
                                                            "recorded")) +
                                   "; Vortex tracks it from here");
            }
        }

        // --- shadPS4 playtime import (PS4) ----------------------------------
        // The same, once per PS4 game: shadPS4's play_time.txt, filed by title
        // id. With no file to read yet the import waits.
        {
            std::map<std::string, long long> ps4Hours;
            bool ps4HoursRead = false;
            bool ps4Readable  = false;
            for (const BridgeGame &bg : internalGames) {
                if (bg.source != "PS4" || bg.ps4TitleId.empty()) continue;
                const std::string key = makePtKey(bg);
                if (launcher_history_imported(key) || play_run_open(key)) continue;

                if (is_ps4_game_running(ps4RefOf(bg))) {
                    vlog::line("Scan", bg.name + ": running -- emulator playtime is imported "
                                       "on the next scan");
                    continue;
                }

                if (!ps4HoursRead) {
                    const Ps4Settings settings = load_ps4_settings();
                    ps4Hours     = read_ps4_playtimes(settings);
                    ps4Readable  = ps4_playtimes_readable(settings);
                    ps4HoursRead = true;
                }
                const auto found = ps4Hours.find(bg.ps4TitleId);
                if (found == ps4Hours.end() && !ps4Readable) continue;
                const long long before = get_play_stat(key).seconds;
                if (found != ps4Hours.end())
                    import_steam_baseline(key, bg.name, found->second);
                mark_launcher_history_imported(key, "ps4");

                const long long added = get_play_stat(key).seconds - before;
                vlog::line("Scan", bg.name + ": emulator playtime " +
                                   (found == ps4Hours.end()
                                        ? std::string("none found")
                                        : "shadPS4 " + vlog::duration(found->second)) +
                                   (added > 0 ? " -- imported " + vlog::duration(added) +
                                                    " beyond what Vortex recorded"
                                              : std::string(" -- nothing beyond what Vortex "
                                                            "recorded")) +
                                   "; Vortex tracks it from here");
            }
        }

        // --- PCSX2 / RetroArch playtime import (PS2) ------------------------
        // The same, once per PS2 game: PCSX2's playtime.dat, filed by the
        // disc's serial, plus RetroArch's runtime logs, filed by the file
        // name. With neither there to read yet the import waits.
        {
            Ps2Playtimes ps2Hours;
            bool ps2HoursRead = false;
            bool ps2Readable  = false;
            for (const BridgeGame &bg : internalGames) {
                if (bg.source != "PS2" || bg.gamePath.empty()) continue;
                const std::string key = makePtKey(bg);
                if (launcher_history_imported(key) || play_run_open(key)) continue;

                if (is_ps2_game_running(ps2RefOf(bg))) {
                    vlog::line("Scan", bg.name + ": running -- emulator playtime is imported "
                                       "on the next scan");
                    continue;
                }

                if (!ps2HoursRead) {
                    const Ps2Settings settings = load_ps2_settings();
                    ps2Hours     = read_ps2_playtimes(settings);
                    ps2Readable  = ps2_playtimes_readable(settings);
                    ps2HoursRead = true;
                }
                bool found = false;
                const Ps2Playtime hours = ps2_playtime_of(ps2Hours, bg.ps2Serial, bg.gamePath, &found);
                if (!found && !ps2Readable) continue;
                const long long before = get_play_stat(key).seconds;
                if (found)
                    import_steam_baseline(key, bg.name, hours.seconds);
                mark_launcher_history_imported(key, "ps2");

                std::string from;
                for (const auto &e : hours.byEmulator)
                    from += (from.empty() ? "" : ", ") + e.first + " " + vlog::duration(e.second);
                const long long added = get_play_stat(key).seconds - before;
                vlog::line("Scan", bg.name + ": emulator playtime " +
                                   (from.empty() ? std::string("none found")
                                                 : from + " = " + vlog::duration(hours.seconds)) +
                                   (added > 0 ? " -- imported " + vlog::duration(added) +
                                                    " beyond what Vortex recorded"
                                              : std::string(" -- nothing beyond what Vortex "
                                                            "recorded")) +
                                   "; Vortex tracks it from here");
            }
        }

        // --- DuckStation / RetroArch playtime import (PS1) ------------------
        // The same, once per PS1 game: DuckStation's playtime.dat, filed by the
        // disc's serial, plus RetroArch's runtime logs, filed by the file
        // name. With neither there to read yet the import waits.
        {
            Ps1Playtimes ps1Hours;
            bool ps1HoursRead = false;
            bool ps1Readable  = false;
            for (const BridgeGame &bg : internalGames) {
                if (bg.source != "PS1" || bg.gamePath.empty()) continue;
                const std::string key = makePtKey(bg);
                if (launcher_history_imported(key) || play_run_open(key)) continue;

                if (is_ps1_game_running(ps1RefOf(bg))) {
                    vlog::line("Scan", bg.name + ": running -- emulator playtime is imported "
                                       "on the next scan");
                    continue;
                }

                if (!ps1HoursRead) {
                    const Ps1Settings settings = load_ps1_settings();
                    ps1Hours     = read_ps1_playtimes(settings);
                    ps1Readable  = ps1_playtimes_readable(settings);
                    ps1HoursRead = true;
                }
                bool found = false;
                const Ps1Playtime hours = ps1_playtime_of(ps1Hours, bg.ps1Serial, bg.gamePath, &found);
                if (!found && !ps1Readable) continue;
                const long long before = get_play_stat(key).seconds;
                if (found)
                    import_steam_baseline(key, bg.name, hours.seconds);
                mark_launcher_history_imported(key, "ps1");

                std::string from;
                for (const auto &e : hours.byEmulator)
                    from += (from.empty() ? "" : ", ") + e.first + " " + vlog::duration(e.second);
                const long long added = get_play_stat(key).seconds - before;
                vlog::line("Scan", bg.name + ": emulator playtime " +
                                   (from.empty() ? std::string("none found")
                                                 : from + " = " + vlog::duration(hours.seconds)) +
                                   (added > 0 ? " -- imported " + vlog::duration(added) +
                                                    " beyond what Vortex recorded"
                                              : std::string(" -- nothing beyond what Vortex "
                                                            "recorded")) +
                                   "; Vortex tracks it from here");
            }
        }

        // --- PPSSPP / RetroArch playtime import (PSP) ------------------------
        // The same, once per PSP game: PPSSPP's [PlayTime] in ppsspp.ini, filed
        // by serial, plus RetroArch's runtime logs, filed by the file name.
        // With neither there to read yet the import waits.
        {
            PspPlaytimes pspHours;
            bool pspHoursRead = false;
            bool pspReadable  = false;
            for (const BridgeGame &bg : internalGames) {
                if (bg.source != "PSP" || bg.gamePath.empty()) continue;
                const std::string key = makePtKey(bg);
                if (launcher_history_imported(key) || play_run_open(key)) continue;

                if (is_psp_game_running(pspRefOf(bg))) {
                    vlog::line("Scan", bg.name + ": running -- emulator playtime is imported "
                                       "on the next scan");
                    continue;
                }

                if (!pspHoursRead) {
                    const PspSettings settings = load_psp_settings();
                    pspHours     = read_psp_playtimes(settings);
                    pspReadable  = psp_playtimes_readable(settings);
                    pspHoursRead = true;
                }
                bool found = false;
                const PspPlaytime hours = psp_playtime_of(pspHours, bg.pspSerial, bg.gamePath, &found);
                if (!found && !pspReadable) continue;
                const long long before = get_play_stat(key).seconds;
                if (found)
                    import_steam_baseline(key, bg.name, hours.seconds);
                mark_launcher_history_imported(key, "psp");

                std::string from;
                for (const auto &e : hours.byEmulator)
                    from += (from.empty() ? "" : ", ") + e.first + " " + vlog::duration(e.second);
                const long long added = get_play_stat(key).seconds - before;
                vlog::line("Scan", bg.name + ": emulator playtime " +
                                   (from.empty() ? std::string("none found")
                                                 : from + " = " + vlog::duration(hours.seconds)) +
                                   (added > 0 ? " -- imported " + vlog::duration(added) +
                                                    " beyond what Vortex recorded"
                                              : std::string(" -- nothing beyond what Vortex "
                                                            "recorded")) +
                                   "; Vortex tracks it from here");
            }
        }

        // --- RetroArch playtime import (N64) -------------------------------
        // The same, once per N64 game, from RetroArch's runtime logs -- the
        // only N64 emulator that counts. Filed by the ROM's file name. With no
        // RetroArch to read yet the import waits.
        {
            std::map<std::string, N64Playtime> n64Hours;
            bool n64HoursRead = false;
            bool n64Readable  = false;
            for (const BridgeGame &bg : internalGames) {
                if (bg.source != "N64" || bg.gamePath.empty()) continue;
                const std::string key = makePtKey(bg);
                if (launcher_history_imported(key) || play_run_open(key)) continue;

                if (is_n64_game_running(n64RefOf(bg))) {
                    vlog::line("Scan", bg.name + ": running -- RetroArch playtime is imported "
                                       "on the next scan");
                    continue;
                }

                if (!n64HoursRead) {
                    const N64Settings settings = load_n64_settings();
                    n64Hours     = read_n64_playtimes(settings);
                    n64Readable  = n64_playtimes_readable(settings);
                    n64HoursRead = true;
                }
                const auto found = n64Hours.find(n64_playtime_key(bg.gamePath));
                if (found == n64Hours.end() && !n64Readable) continue;
                const long long before = get_play_stat(key).seconds;
                if (found != n64Hours.end())
                    import_steam_baseline(key, bg.name, found->second.seconds);
                mark_launcher_history_imported(key, "n64");

                std::string from;
                if (found != n64Hours.end())
                    for (const auto &e : found->second.byEmulator)
                        from += (from.empty() ? "" : ", ") + e.first + " " +
                                vlog::duration(e.second);
                const long long added = get_play_stat(key).seconds - before;
                vlog::line("Scan", bg.name + ": emulator playtime " +
                                   (from.empty() ? std::string("none found")
                                                 : from + " = " +
                                                       vlog::duration(found->second.seconds)) +
                                   (added > 0 ? " -- imported " + vlog::duration(added) +
                                                    " beyond what Vortex recorded"
                                              : std::string(" -- nothing beyond what Vortex "
                                                            "recorded")) +
                                   "; Vortex tracks it from here");
            }
        }

        // --- RetroArch playtime import (Atari 2600) ------------------------
        // The same, once per Atari 2600 game, from RetroArch's runtime logs;
        // Stella counts nothing. A zip may be logged under its own name or
        // the ROM's inside it. With no RetroArch to read yet the import waits.
        {
            std::map<std::string, A2600Playtime> a2600Hours;
            bool a2600HoursRead = false;
            bool a2600Readable  = false;
            for (const BridgeGame &bg : internalGames) {
                if (bg.source != "Atari 2600" || bg.gamePath.empty()) continue;
                const std::string key = makePtKey(bg);
                if (launcher_history_imported(key) || play_run_open(key)) continue;

                if (is_a2600_game_running(a2600RefOf(bg))) {
                    vlog::line("Scan", bg.name + ": running -- RetroArch playtime is imported "
                                       "on the next scan");
                    continue;
                }

                if (!a2600HoursRead) {
                    const A2600Settings settings = load_a2600_settings();
                    a2600Hours     = read_a2600_playtimes(settings);
                    a2600Readable  = a2600_playtimes_readable(settings);
                    a2600HoursRead = true;
                }
                long long seconds = 0;
                std::string from;
                for (const std::string &name : a2600_playtime_keys(bg.gamePath)) {
                    const auto found = a2600Hours.find(name);
                    if (found == a2600Hours.end()) continue;
                    seconds += found->second.seconds;
                    for (const auto &e : found->second.byEmulator)
                        from += (from.empty() ? "" : ", ") + e.first + " " +
                                vlog::duration(e.second);
                }
                if (from.empty() && !a2600Readable) continue;
                const long long before = get_play_stat(key).seconds;
                if (seconds > 0)
                    import_steam_baseline(key, bg.name, seconds);
                mark_launcher_history_imported(key, "atari2600");

                const long long added = get_play_stat(key).seconds - before;
                vlog::line("Scan", bg.name + ": emulator playtime " +
                                   (from.empty() ? std::string("none found")
                                                 : from + " = " + vlog::duration(seconds)) +
                                   (added > 0 ? " -- imported " + vlog::duration(added) +
                                                    " beyond what Vortex recorded"
                                              : std::string(" -- nothing beyond what Vortex "
                                                            "recorded")) +
                                   "; Vortex tracks it from here");
            }
        }

        // --- RetroArch playtime import (Atari 5200) ------------------------
        // The same, once per Atari 5200 game, from RetroArch's runtime logs;
        // Altirra counts nothing. A zip may be logged under its own name or
        // the ROM's inside it. With no RetroArch to read yet the import waits.
        {
            std::map<std::string, A5200Playtime> a5200Hours;
            bool a5200HoursRead = false;
            bool a5200Readable  = false;
            for (const BridgeGame &bg : internalGames) {
                if (bg.source != "Atari 5200" || bg.gamePath.empty()) continue;
                const std::string key = makePtKey(bg);
                if (launcher_history_imported(key) || play_run_open(key)) continue;

                if (is_a5200_game_running(a5200RefOf(bg))) {
                    vlog::line("Scan", bg.name + ": running -- RetroArch playtime is imported "
                                       "on the next scan");
                    continue;
                }

                if (!a5200HoursRead) {
                    const A5200Settings settings = load_a5200_settings();
                    a5200Hours     = read_a5200_playtimes(settings);
                    a5200Readable  = a5200_playtimes_readable(settings);
                    a5200HoursRead = true;
                }
                long long seconds = 0;
                std::string from;
                for (const std::string &name : a5200_playtime_keys(bg.gamePath)) {
                    const auto found = a5200Hours.find(name);
                    if (found == a5200Hours.end()) continue;
                    seconds += found->second.seconds;
                    for (const auto &e : found->second.byEmulator)
                        from += (from.empty() ? "" : ", ") + e.first + " " +
                                vlog::duration(e.second);
                }
                if (from.empty() && !a5200Readable) continue;
                const long long before = get_play_stat(key).seconds;
                if (seconds > 0)
                    import_steam_baseline(key, bg.name, seconds);
                mark_launcher_history_imported(key, "atari5200");

                const long long added = get_play_stat(key).seconds - before;
                vlog::line("Scan", bg.name + ": emulator playtime " +
                                   (from.empty() ? std::string("none found")
                                                 : from + " = " + vlog::duration(seconds)) +
                                   (added > 0 ? " -- imported " + vlog::duration(added) +
                                                    " beyond what Vortex recorded"
                                              : std::string(" -- nothing beyond what Vortex "
                                                            "recorded")) +
                                   "; Vortex tracks it from here");
            }
        }

        // --- RetroArch playtime import (Atari 7800) ------------------------
        // The same, once per Atari 7800 game, from RetroArch's runtime logs;
        // A7800 counts nothing. An archive may be logged under its own name or
        // the ROM's inside it. With no RetroArch to read yet the import waits.
        {
            std::map<std::string, A7800Playtime> a7800Hours;
            bool a7800HoursRead = false;
            bool a7800Readable  = false;
            for (const BridgeGame &bg : internalGames) {
                if (bg.source != "Atari 7800" || bg.gamePath.empty()) continue;
                const std::string key = makePtKey(bg);
                if (launcher_history_imported(key) || play_run_open(key)) continue;

                if (is_a7800_game_running(a7800RefOf(bg))) {
                    vlog::line("Scan", bg.name + ": running -- RetroArch playtime is imported "
                                       "on the next scan");
                    continue;
                }

                if (!a7800HoursRead) {
                    const A7800Settings settings = load_a7800_settings();
                    a7800Hours     = read_a7800_playtimes(settings);
                    a7800Readable  = a7800_playtimes_readable(settings);
                    a7800HoursRead = true;
                }
                long long seconds = 0;
                std::string from;
                for (const std::string &name : a7800_playtime_keys(bg.gamePath)) {
                    const auto found = a7800Hours.find(name);
                    if (found == a7800Hours.end()) continue;
                    seconds += found->second.seconds;
                    for (const auto &e : found->second.byEmulator)
                        from += (from.empty() ? "" : ", ") + e.first + " " +
                                vlog::duration(e.second);
                }
                if (from.empty() && !a7800Readable) continue;
                const long long before = get_play_stat(key).seconds;
                if (seconds > 0)
                    import_steam_baseline(key, bg.name, seconds);
                mark_launcher_history_imported(key, "atari7800");

                const long long added = get_play_stat(key).seconds - before;
                vlog::line("Scan", bg.name + ": emulator playtime " +
                                   (from.empty() ? std::string("none found")
                                                 : from + " = " + vlog::duration(seconds)) +
                                   (added > 0 ? " -- imported " + vlog::duration(added) +
                                                    " beyond what Vortex recorded"
                                              : std::string(" -- nothing beyond what Vortex "
                                                            "recorded")) +
                                   "; Vortex tracks it from here");
            }
        }

        // --- RetroArch playtime import (Atari Jaguar) ------------------------
        // The same, once per Atari Jaguar game, from RetroArch's runtime logs;
        // BigPEmu counts nothing. An archive may be logged under its own name or
        // the ROM's inside it. With no RetroArch to read yet the import waits.
        {
            std::map<std::string, JaguarPlaytime> jaguarHours;
            bool jaguarHoursRead = false;
            bool jaguarReadable  = false;
            for (const BridgeGame &bg : internalGames) {
                if (bg.source != "Atari Jaguar" || bg.gamePath.empty()) continue;
                const std::string key = makePtKey(bg);
                if (launcher_history_imported(key) || play_run_open(key)) continue;

                if (is_jaguar_game_running(jaguarRefOf(bg))) {
                    vlog::line("Scan", bg.name + ": running -- RetroArch playtime is imported "
                                       "on the next scan");
                    continue;
                }

                if (!jaguarHoursRead) {
                    const JaguarSettings settings = load_jaguar_settings();
                    jaguarHours     = read_jaguar_playtimes(settings);
                    jaguarReadable  = jaguar_playtimes_readable(settings);
                    jaguarHoursRead = true;
                }
                long long seconds = 0;
                std::string from;
                for (const std::string &name : jaguar_playtime_keys(bg.gamePath)) {
                    const auto found = jaguarHours.find(name);
                    if (found == jaguarHours.end()) continue;
                    seconds += found->second.seconds;
                    for (const auto &e : found->second.byEmulator)
                        from += (from.empty() ? "" : ", ") + e.first + " " +
                                vlog::duration(e.second);
                }
                if (from.empty() && !jaguarReadable) continue;
                const long long before = get_play_stat(key).seconds;
                if (seconds > 0)
                    import_steam_baseline(key, bg.name, seconds);
                mark_launcher_history_imported(key, "atarijaguar");

                const long long added = get_play_stat(key).seconds - before;
                vlog::line("Scan", bg.name + ": emulator playtime " +
                                   (from.empty() ? std::string("none found")
                                                 : from + " = " + vlog::duration(seconds)) +
                                   (added > 0 ? " -- imported " + vlog::duration(added) +
                                                    " beyond what Vortex recorded"
                                              : std::string(" -- nothing beyond what Vortex "
                                                            "recorded")) +
                                   "; Vortex tracks it from here");
            }
        }

        // --- RetroArch playtime import (Genesis, 32X, Sega CD) --------------
        // The same, once per game of the three, from RetroArch's runtime logs;
        // the other emulators count nothing. An archive may be logged under its
        // own name or the ROM's inside it. With no RetroArch to read yet the
        // import waits.
        {
            std::map<std::string, GenesisPlaytime> genesisHours;
            bool genesisHoursRead = false;
            bool genesisReadable  = false;
            for (const BridgeGame &bg : internalGames) {
                if (!is_sega_source(bg.source) || bg.gamePath.empty()) continue;
                const std::string key = makePtKey(bg);
                if (launcher_history_imported(key) || play_run_open(key)) continue;

                if (is_genesis_game_running(genesisRefOf(bg))) {
                    vlog::line("Scan", bg.name + ": running -- RetroArch playtime is imported "
                                       "on the next scan");
                    continue;
                }

                if (!genesisHoursRead) {
                    const GenesisSettings settings = load_genesis_settings();
                    genesisHours     = read_genesis_playtimes(settings);
                    genesisReadable  = genesis_playtimes_readable(settings);
                    genesisHoursRead = true;
                }
                long long seconds = 0;
                std::string from;
                for (const std::string &name : genesis_playtime_keys(bg.gamePath)) {
                    const auto found = genesisHours.find(name);
                    if (found == genesisHours.end()) continue;
                    seconds += found->second.seconds;
                    for (const auto &e : found->second.byEmulator)
                        from += (from.empty() ? "" : ", ") + e.first + " " +
                                vlog::duration(e.second);
                }
                if (from.empty() && !genesisReadable) continue;
                const long long before = get_play_stat(key).seconds;
                if (seconds > 0)
                    import_steam_baseline(key, bg.name, seconds);
                mark_launcher_history_imported(key, "genesis");

                const long long added = get_play_stat(key).seconds - before;
                vlog::line("Scan", bg.name + ": emulator playtime " +
                                   (from.empty() ? std::string("none found")
                                                 : from + " = " + vlog::duration(seconds)) +
                                   (added > 0 ? " -- imported " + vlog::duration(added) +
                                                    " beyond what Vortex recorded"
                                              : std::string(" -- nothing beyond what Vortex "
                                                            "recorded")) +
                                   "; Vortex tracks it from here");
            }
        }

        // --- RetroArch playtime import (Saturn) -----------------------------
        // The same, once per Saturn game, over all its discs; the other
        // emulators count nothing Vortex can use.
        {
            std::map<std::string, SaturnPlaytime> saturnHours;
            bool saturnHoursRead = false;
            bool saturnReadable  = false;
            for (const BridgeGame &bg : internalGames) {
                if (bg.source != "Saturn" || bg.gamePath.empty()) continue;
                const std::string key = makePtKey(bg);
                if (launcher_history_imported(key) || play_run_open(key)) continue;

                if (is_saturn_game_running(saturnRefOf(bg))) {
                    vlog::line("Scan", bg.name + ": running -- RetroArch playtime is imported "
                                       "on the next scan");
                    continue;
                }

                if (!saturnHoursRead) {
                    const SaturnSettings settings = load_saturn_settings();
                    saturnHours     = read_saturn_playtimes(settings);
                    saturnReadable  = saturn_playtimes_readable(settings);
                    saturnHoursRead = true;
                }
                long long seconds = 0;
                std::string from;
                for (const std::string &name : saturn_playtime_keys(bg.gamePath)) {
                    const auto found = saturnHours.find(name);
                    if (found == saturnHours.end()) continue;
                    seconds += found->second.seconds;
                    for (const auto &e : found->second.byEmulator)
                        from += (from.empty() ? "" : ", ") + e.first + " " +
                                vlog::duration(e.second);
                }
                if (from.empty() && !saturnReadable) continue;
                const long long before = get_play_stat(key).seconds;
                if (seconds > 0)
                    import_steam_baseline(key, bg.name, seconds);
                mark_launcher_history_imported(key, "saturn");

                const long long added = get_play_stat(key).seconds - before;
                vlog::line("Scan", bg.name + ": emulator playtime " +
                                   (from.empty() ? std::string("none found")
                                                 : from + " = " + vlog::duration(seconds)) +
                                   (added > 0 ? " -- imported " + vlog::duration(added) +
                                                    " beyond what Vortex recorded"
                                              : std::string(" -- nothing beyond what Vortex "
                                                            "recorded")) +
                                   "; Vortex tracks it from here");
            }
        }

        // --- RetroArch playtime import (Dreamcast) --------------------------
        // The same, once per Dreamcast game, over all its discs;
        // Flycast itself counts nothing.
        {
            std::map<std::string, DreamcastPlaytime> dreamcastHours;
            bool dreamcastHoursRead = false;
            bool dreamcastReadable  = false;
            for (const BridgeGame &bg : internalGames) {
                if (bg.source != "Dreamcast" || bg.gamePath.empty()) continue;
                const std::string key = makePtKey(bg);
                if (launcher_history_imported(key) || play_run_open(key)) continue;

                if (is_dreamcast_game_running(dreamcastRefOf(bg))) {
                    vlog::line("Scan", bg.name + ": running -- RetroArch playtime is imported "
                                       "on the next scan");
                    continue;
                }

                if (!dreamcastHoursRead) {
                    const DreamcastSettings settings = load_dreamcast_settings();
                    dreamcastHours     = read_dreamcast_playtimes(settings);
                    dreamcastReadable  = dreamcast_playtimes_readable(settings);
                    dreamcastHoursRead = true;
                }
                long long seconds = 0;
                std::string from;
                for (const std::string &name : dreamcast_playtime_keys(bg.gamePath)) {
                    const auto found = dreamcastHours.find(name);
                    if (found == dreamcastHours.end()) continue;
                    seconds += found->second.seconds;
                    for (const auto &e : found->second.byEmulator)
                        from += (from.empty() ? "" : ", ") + e.first + " " +
                                vlog::duration(e.second);
                }
                if (from.empty() && !dreamcastReadable) continue;
                const long long before = get_play_stat(key).seconds;
                if (seconds > 0)
                    import_steam_baseline(key, bg.name, seconds);
                mark_launcher_history_imported(key, "dreamcast");

                const long long added = get_play_stat(key).seconds - before;
                vlog::line("Scan", bg.name + ": emulator playtime " +
                                   (from.empty() ? std::string("none found")
                                                 : from + " = " + vlog::duration(seconds)) +
                                   (added > 0 ? " -- imported " + vlog::duration(added) +
                                                    " beyond what Vortex recorded"
                                              : std::string(" -- nothing beyond what Vortex "
                                                            "recorded")) +
                                   "; Vortex tracks it from here");
            }
        }

        // --- RetroArch playtime import (CD-i) -------------------------------
        // The same, once per CD-i game, over all its discs;
        // openCDi itself counts nothing.
        {
            std::map<std::string, CdiPlaytime> cdiHours;
            bool cdiHoursRead = false;
            bool cdiReadable  = false;
            for (const BridgeGame &bg : internalGames) {
                if (bg.source != "CD-i" || bg.gamePath.empty()) continue;
                const std::string key = makePtKey(bg);
                if (launcher_history_imported(key) || play_run_open(key)) continue;

                if (is_cdi_game_running(cdiRefOf(bg))) {
                    vlog::line("Scan", bg.name + ": running -- RetroArch playtime is imported "
                                       "on the next scan");
                    continue;
                }

                if (!cdiHoursRead) {
                    const CdiSettings settings = load_cdi_settings();
                    cdiHours     = read_cdi_playtimes(settings);
                    cdiReadable  = cdi_playtimes_readable(settings);
                    cdiHoursRead = true;
                }
                long long seconds = 0;
                std::string from;
                for (const std::string &name : cdi_playtime_keys(bg.gamePath)) {
                    const auto found = cdiHours.find(name);
                    if (found == cdiHours.end()) continue;
                    seconds += found->second.seconds;
                    for (const auto &e : found->second.byEmulator)
                        from += (from.empty() ? "" : ", ") + e.first + " " +
                                vlog::duration(e.second);
                }
                if (from.empty() && !cdiReadable) continue;
                const long long before = get_play_stat(key).seconds;
                if (seconds > 0)
                    import_steam_baseline(key, bg.name, seconds);
                mark_launcher_history_imported(key, "cdi");

                const long long added = get_play_stat(key).seconds - before;
                vlog::line("Scan", bg.name + ": emulator playtime " +
                                   (from.empty() ? std::string("none found")
                                                 : from + " = " + vlog::duration(seconds)) +
                                   (added > 0 ? " -- imported " + vlog::duration(added) +
                                                    " beyond what Vortex recorded"
                                              : std::string(" -- nothing beyond what Vortex "
                                                            "recorded")) +
                                   "; Vortex tracks it from here");
            }
        }

        // --- RetroArch playtime import (NES) -------------------------------
        // The same, once per NES game, from RetroArch's runtime logs -- the
        // only NES emulator that counts. Filed by the ROM's file name. With no
        // RetroArch to read yet the import waits.
        {
            std::map<std::string, NesPlaytime> nesHours;
            bool nesHoursRead = false;
            bool nesReadable  = false;
            for (const BridgeGame &bg : internalGames) {
                if (bg.source != "NES" || bg.gamePath.empty()) continue;
                const std::string key = makePtKey(bg);
                if (launcher_history_imported(key) || play_run_open(key)) continue;

                if (is_nes_game_running(nesRefOf(bg))) {
                    vlog::line("Scan", bg.name + ": running -- RetroArch playtime is imported "
                                       "on the next scan");
                    continue;
                }

                if (!nesHoursRead) {
                    const NesSettings settings = load_nes_settings();
                    nesHours     = read_nes_playtimes(settings);
                    nesReadable  = nes_playtimes_readable(settings);
                    nesHoursRead = true;
                }
                const auto found = nesHours.find(nes_playtime_key(bg.gamePath));
                if (found == nesHours.end() && !nesReadable) continue;
                const long long before = get_play_stat(key).seconds;
                if (found != nesHours.end())
                    import_steam_baseline(key, bg.name, found->second.seconds);
                mark_launcher_history_imported(key, "nes");

                std::string from;
                if (found != nesHours.end())
                    for (const auto &e : found->second.byEmulator)
                        from += (from.empty() ? "" : ", ") + e.first + " " +
                                vlog::duration(e.second);
                const long long added = get_play_stat(key).seconds - before;
                vlog::line("Scan", bg.name + ": emulator playtime " +
                                   (from.empty() ? std::string("none found")
                                                 : from + " = " +
                                                       vlog::duration(found->second.seconds)) +
                                   (added > 0 ? " -- imported " + vlog::duration(added) +
                                                    " beyond what Vortex recorded"
                                              : std::string(" -- nothing beyond what Vortex "
                                                            "recorded")) +
                                   "; Vortex tracks it from here");
            }
        }

        // --- RetroArch playtime import (SNES) ------------------------------
        // The same, once per SNES game, from RetroArch's runtime logs -- the
        // only SNES emulator that counts. Filed by the ROM's file name. With no
        // RetroArch to read yet the import waits.
        {
            std::map<std::string, SnesPlaytime> snesHours;
            bool snesHoursRead = false;
            bool snesReadable  = false;
            for (const BridgeGame &bg : internalGames) {
                if (bg.source != "SNES" || bg.gamePath.empty()) continue;
                const std::string key = makePtKey(bg);
                if (launcher_history_imported(key) || play_run_open(key)) continue;

                if (is_snes_game_running(snesRefOf(bg))) {
                    vlog::line("Scan", bg.name + ": running -- RetroArch playtime is imported "
                                       "on the next scan");
                    continue;
                }

                if (!snesHoursRead) {
                    const SnesSettings settings = load_snes_settings();
                    snesHours     = read_snes_playtimes(settings);
                    snesReadable  = snes_playtimes_readable(settings);
                    snesHoursRead = true;
                }
                const auto found = snesHours.find(snes_playtime_key(bg.gamePath));
                if (found == snesHours.end() && !snesReadable) continue;
                const long long before = get_play_stat(key).seconds;
                if (found != snesHours.end())
                    import_steam_baseline(key, bg.name, found->second.seconds);
                mark_launcher_history_imported(key, "snes");

                std::string from;
                if (found != snesHours.end())
                    for (const auto &e : found->second.byEmulator)
                        from += (from.empty() ? "" : ", ") + e.first + " " +
                                vlog::duration(e.second);
                const long long added = get_play_stat(key).seconds - before;
                vlog::line("Scan", bg.name + ": emulator playtime " +
                                   (from.empty() ? std::string("none found")
                                                 : from + " = " +
                                                       vlog::duration(found->second.seconds)) +
                                   (added > 0 ? " -- imported " + vlog::duration(added) +
                                                    " beyond what Vortex recorded"
                                              : std::string(" -- nothing beyond what Vortex "
                                                            "recorded")) +
                                   "; Vortex tracks it from here");
            }
        }

        // --- RetroArch playtime import (Game Boy, GBA) ----------------------
        // The same, once per Game Boy or GBA game, from RetroArch's runtime
        // logs -- the only Game Boy emulator that counts. Filed by the ROM's
        // file name. With no RetroArch to read yet the import waits.
        {
            std::map<std::string, GbPlaytime> gbHours;
            bool gbHoursRead = false;
            bool gbReadable  = false;
            for (const BridgeGame &bg : internalGames) {
                if ((bg.source != "Game Boy" && bg.source != "GBA") || bg.gamePath.empty())
                    continue;
                const std::string key = makePtKey(bg);
                if (launcher_history_imported(key) || play_run_open(key)) continue;

                if (is_gb_game_running(gbRefOf(bg))) {
                    vlog::line("Scan", bg.name + ": running -- RetroArch playtime is imported "
                                       "on the next scan");
                    continue;
                }

                if (!gbHoursRead) {
                    const GbSettings settings = load_gb_settings();
                    gbHours     = read_gb_playtimes(settings);
                    gbReadable  = gb_playtimes_readable(settings);
                    gbHoursRead = true;
                }
                const auto found = gbHours.find(gb_playtime_key(bg.gamePath));
                if (found == gbHours.end() && !gbReadable) continue;
                const long long before = get_play_stat(key).seconds;
                if (found != gbHours.end())
                    import_steam_baseline(key, bg.name, found->second.seconds);
                mark_launcher_history_imported(key, "gb");

                std::string from;
                if (found != gbHours.end())
                    for (const auto &e : found->second.byEmulator)
                        from += (from.empty() ? "" : ", ") + e.first + " " +
                                vlog::duration(e.second);
                const long long added = get_play_stat(key).seconds - before;
                vlog::line("Scan", bg.name + ": emulator playtime " +
                                   (from.empty() ? std::string("none found")
                                                 : from + " = " +
                                                       vlog::duration(found->second.seconds)) +
                                   (added > 0 ? " -- imported " + vlog::duration(added) +
                                                    " beyond what Vortex recorded"
                                              : std::string(" -- nothing beyond what Vortex "
                                                            "recorded")) +
                                   "; Vortex tracks it from here");
            }
        }

        // --- Dolphin / RetroArch playtime import (GameCube) -----------------
        // The same, once per GameCube game: Dolphin's TimePlayed.ini, filed by
        // the game id, plus RetroArch's runtime logs, filed by the file name.
        // With neither there to read yet the import waits.
        {
            GcPlaytimes gcHours;
            bool gcHoursRead = false;
            bool gcReadable  = false;
            for (const BridgeGame &bg : internalGames) {
                if (bg.source != "GameCube" || bg.gamePath.empty()) continue;
                const std::string key = makePtKey(bg);
                if (launcher_history_imported(key) || play_run_open(key)) continue;

                if (is_gc_game_running(gcRefOf(bg))) {
                    vlog::line("Scan", bg.name + ": running -- emulator playtime is imported "
                                       "on the next scan");
                    continue;
                }

                if (!gcHoursRead) {
                    const GcSettings settings = load_gc_settings();
                    gcHours     = read_gc_playtimes(settings);
                    gcReadable  = gc_playtimes_readable(settings);
                    gcHoursRead = true;
                }
                bool found = false;
                const GcPlaytime hours = gc_playtime_of(gcHours, bg.gcGameId, bg.gamePath, &found);
                if (!found && !gcReadable) continue;
                const long long before = get_play_stat(key).seconds;
                if (found)
                    import_steam_baseline(key, bg.name, hours.seconds);
                mark_launcher_history_imported(key, "gamecube");

                std::string from;
                for (const auto &e : hours.byEmulator)
                    from += (from.empty() ? "" : ", ") + e.first + " " + vlog::duration(e.second);
                const long long added = get_play_stat(key).seconds - before;
                vlog::line("Scan", bg.name + ": emulator playtime " +
                                   (from.empty() ? std::string("none found")
                                                 : from + " = " + vlog::duration(hours.seconds)) +
                                   (added > 0 ? " -- imported " + vlog::duration(added) +
                                                    " beyond what Vortex recorded"
                                              : std::string(" -- nothing beyond what Vortex "
                                                            "recorded")) +
                                   "; Vortex tracks it from here");
            }
        }

        // --- Dolphin playtime import (Wii) ------------------------------------
        // The same, once per Wii game: Dolphin's TimePlayed.ini, filed by the
        // game id. With no Dolphin data folder to read yet the import waits.
        {
            std::map<std::string, long long> wiiHours;
            bool wiiHoursRead = false;
            bool wiiReadable  = false;
            for (const BridgeGame &bg : internalGames) {
                if (bg.source != "Wii" || bg.gamePath.empty()) continue;
                const std::string key = makePtKey(bg);
                if (launcher_history_imported(key) || play_run_open(key)) continue;

                if (is_wii_game_running(wiiRefOf(bg))) {
                    vlog::line("Scan", bg.name + ": running -- emulator playtime is imported "
                                       "on the next scan");
                    continue;
                }

                if (!wiiHoursRead) {
                    const WiiSettings settings = load_wii_settings();
                    wiiHours     = read_wii_playtimes(settings);
                    wiiReadable  = wii_playtimes_readable(settings);
                    wiiHoursRead = true;
                }
                const auto it = bg.wiiGameId.empty() ? wiiHours.end()
                                                     : wiiHours.find(bg.wiiGameId);
                const bool found = it != wiiHours.end();
                if (!found && !wiiReadable) continue;
                const long long seconds = found ? it->second : 0;
                const long long before = get_play_stat(key).seconds;
                if (found)
                    import_steam_baseline(key, bg.name, seconds);
                mark_launcher_history_imported(key, "wii");

                const long long added = get_play_stat(key).seconds - before;
                vlog::line("Scan", bg.name + ": emulator playtime " +
                                   (!found ? std::string("none found")
                                           : "Dolphin " + vlog::duration(seconds)) +
                                   (added > 0 ? " -- imported " + vlog::duration(added) +
                                                    " beyond what Vortex recorded"
                                              : std::string(" -- nothing beyond what Vortex "
                                                            "recorded")) +
                                   "; Vortex tracks it from here");
            }
        }

        // --- Cemu playtime import (Wii U) -------------------------------------
        // The same, once per Wii U game: Cemu's PlayStats.dat, filed by the
        // title id, in whole minutes. With no Cemu storage folder to read yet
        // the import waits.
        {
            std::map<std::string, long long> wiiuHours;
            bool wiiuHoursRead = false;
            bool wiiuReadable  = false;
            for (const BridgeGame &bg : internalGames) {
                if (bg.source != "Wii U" || bg.gamePath.empty()) continue;
                const std::string key = makePtKey(bg);
                if (launcher_history_imported(key) || play_run_open(key)) continue;

                if (is_wiiu_game_running(wiiuRefOf(bg))) {
                    vlog::line("Scan", bg.name + ": running -- emulator playtime is imported "
                                       "on the next scan");
                    continue;
                }

                if (!wiiuHoursRead) {
                    const WiiUSettings settings = load_wiiu_settings();
                    wiiuHours     = read_wiiu_playtimes(settings);
                    wiiuReadable  = wiiu_playtimes_readable(settings);
                    wiiuHoursRead = true;
                }
                const auto it = bg.wiiuTitleId.empty() ? wiiuHours.end()
                                                       : wiiuHours.find(bg.wiiuTitleId);
                const bool found = it != wiiuHours.end();
                if (!found && !wiiuReadable) continue;
                const long long seconds = found ? it->second : 0;
                const long long before = get_play_stat(key).seconds;
                if (found)
                    import_steam_baseline(key, bg.name, seconds);
                mark_launcher_history_imported(key, "wiiu");

                const long long added = get_play_stat(key).seconds - before;
                vlog::line("Scan", bg.name + ": emulator playtime " +
                                   (!found ? std::string("none found")
                                           : "Cemu " + vlog::duration(seconds)) +
                                   (added > 0 ? " -- imported " + vlog::duration(added) +
                                                    " beyond what Vortex recorded"
                                              : std::string(" -- nothing beyond what Vortex "
                                                            "recorded")) +
                                   "; Vortex tracks it from here");
            }
        }

        // Real outcomes, not a separate poll: whether the keys WORK is a
        // different question from whether they are present, and only the
        // calls that actually went out can answer it.
        {
            const bool authOk = igdb_last_auth_ok();
            QMetaObject::invokeMethod(this, [this, authOk]() {
                if (m_igdbAuthOk != authOk) {
                    m_igdbAuthOk = authOk;
                    emit credentialsChanged();
                }
            }, Qt::QueuedConnection);
        }

        // --- Pass 3: artwork ----------------------------------------------
        // Steam games carry their appid, so SteamGridDB matches the game that
        // is installed rather than whatever its title search ranks first.
        std::vector<SgdbArtRequest> allNames;
        allNames.reserve(internalGames.size());
        for (const BridgeGame &bg : internalGames)
            allNames.push_back(artRequestOf(bg));

        // A refresh downloads everything again into a folder of its own,
        // then swaps in what came back (swapInRefreshedArt), so the cards keep
        // their art throughout and lose none to a failed request.
        const fs::path stagingRoot = baseDir / "Images.refresh";
        const char *artPhase = refreshArt ? "Refreshing artwork" : "Downloading artwork";
        if (refreshArt) {
            std::error_code ec;
            fs::remove_all(stagingRoot, ec);   // a refresh cut short last time
            vlog::phase("Refreshing artwork");
        }
        reportScanProgress(artPhase, 0, total);
        if (!allNames.empty()) {
            ensure_steamgriddb_images(
                allNames, (refreshArt ? stagingRoot : imagesRoot).string(),
                [this, artPhase](int done, int count, const std::string &) {
                    reportScanProgress(artPhase, done, count);
                });
        }
        if (refreshArt) {
            const bool authOk = steamgriddb_last_auth_ok();
            const int replaced = swapInRefreshedArt(stagingRoot, imagesRoot, internalGames);
            vlog::line("Artwork", "refresh: new art for " + std::to_string(replaced) + " of "
                                      + std::to_string(total) + " games");
            if (replaced > 0)
                g_artUrlRevision.fetch_add(1);
            QString details;
            if (replaced > 0)
                details = QStringLiteral("New artwork for %1 of %2 games.")
                              .arg(replaced).arg(total);
            else if (!authOk)
                details = QStringLiteral("SteamGridDB refused the key, so no artwork "
                                         "was replaced. Check it under Connections.");
            else
                details = QStringLiteral("SteamGridDB sent nothing new. Check your "
                                         "connection; the old artwork is kept.");
            QMetaObject::invokeMethod(this, [this, ok = replaced > 0, details]() {
                finishArtworkRefresh(ok, details);
            }, Qt::QueuedConnection);
        }

        // SteamGridDB has no hero for some games that Steam itself ships one
        // for, which left their banner as bare fill behind the logo.
        {
            std::vector<SteamHeroRequest> steamHeroes;
            for (const BridgeGame &bg : internalGames)
                if (bg.source == "Steam" && bg.appid > 0)
                    steamHeroes.push_back({ bg.name, bg.appid });
            ensure_steam_hero_fallback(steamHeroes, imagesRoot.string());
        }

        {
            const bool artOk = steamgriddb_last_auth_ok();
            QMetaObject::invokeMethod(this, [this, artOk]() {
                if (m_artworkAuthOk != artOk) {
                    m_artworkAuthOk = artOk;
                    emit credentialsChanged();
                }
            }, Qt::QueuedConnection);
        }

        // Artwork changed the files buildGameMap() resolves paths against, so
        // every row is rebuilt once here rather than once per download.
        for (int i = 0; i < total; ++i)
            updateGameRow(i, internalGames[i]);

        const double elapsed =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - scanStart).count();
        vlog::phase_done("Scan", elapsed, total, 0, 0, 0);

        // --- Pass 4: push the library into the analytics database ----------
        // Without this the database stays empty on a fresh install: the sync
        // used to run only after a play session, so a new user got
        // "ML unavailable" until they had played and quit a game. Runs here,
        // on the scan thread, because the delivery below is on the main thread
        // and this spawns an interpreter.
        //
        // First what was played, and closed, since the imports: a session's id
        // in the database holds its key, so one synced under the provisional
        // key and moved afterwards would be in there twice.
        moveScanPlaytime(internalGames, scanKeys, true);

        // writeInstalledGames() has to precede it -- sync_local_data.py reads
        // installed_games.txt to decide what is still installed.
        writeInstalledGames(baseDir, internalGames);
        // LibraryWatch reloads from it, so a game this scan added is watched at
        // once. Also current for a tray started at sign-in, before the launcher
        // has been opened and closed again.
        writeTrayWatchlist(baseDir, internalGames);

        {
            const std::optional<fs::path> syncScript =
                existingPath(analyticsDir(baseDir) / "sync_local_data.py");
            if (syncScript) {
                vlog::phase("Sync to database");
                QString syncDetails, syncOut;
                const bool syncOk = runPythonScript(*syncScript, &syncDetails, &syncOut);
                if (syncOk) {
                    vlog::item("Sync", "sync_local_data.py", vlog::Status::Ok,
                               syncOut.trimmed().remove('\r').replace('\n', " | ").toStdString());
                } else {
                    // A failed sync means the recommender is about to run
                    // against stale or absent data, so the reason has to be in
                    // the log rather than inferred from a bad result.
                    vlog::item("Sync", "sync_local_data.py", vlog::Status::Fail,
                               syncDetails.isEmpty() ? "no output"
                                                     : syncDetails.toStdString());
                }
            }
        }

        // --- Deliver -------------------------------------------------------
        // From here the block below owns clearing the scan state; the guard
        // exists only for the paths that never reach this point.
        guard.armed = false;

        QMetaObject::invokeMethod(this, [this, internalGames, scanKeys]() mutable {
            m_internalGames = std::move(internalGames);
            m_libraryResolved = true;
            followPlayKeys();
            finishScanPlays(scanKeys);
            updateWatchRunning();
            if (!m_launchingGames.isEmpty() || !m_playRunning.isEmpty())
                emit launchStateChanged();
            setScanProgress(false, QString(), 0, 0);
            setLoading(false);

            // Again now that the rows are final: pass 2 resolves IGDB ids (which
            // changes the playtime key) and renames local games, and pass 3 fills
            // in the artwork the ledger keeps its own copy of.
            syncPlayedLedger();

            // The installed set has changed, so has what is NOT installed.
            pollSteamAccount();
            rebuildOwnedSteamGames();
            requestOwnedSteamRefresh(false);
            rebuildOwnedEpicGames();
            requestOwnedEpicRefresh(false);
            refreshEpicImportable();
            checkEpicUpdates();
            importEpicPlaytime();

            if (m_rescanQueued) {
                m_rescanQueued = false;
                loadGames();          // picks up folders added during this scan
            } else {
                // installed_games.txt and the database sync already happened
                // on the scan thread above, so the recommender is reading
                // current data by the time it starts.
                loadRecommendations();
                // IGDB ids are final now: fetch every installed game's details
                // ahead of its page. Free when everything is cached and fresh.
                prefetchLibraryDetails();
                measureLibrarySizes();
                queueMetadataFill();
            }
        }, Qt::QueuedConnection);
    });

    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
}

// Replace one row in place and schedule a coalesced notify.
//
// In place, and WITHOUT gameListChanged: the library grid binds to a plain JS
// array, so a notify hands GridView a new array, rebuilds every delegate and
// throws away the scroll position and controller focus. Doing that once per
// downloaded cover would make the grid unusable for the whole scan -- which is
// the opposite of the point. Mutating the map and bumping artRevision instead
// re-evaluates only the bindings that mention it.
void VortexBridge::updateGameRow(int index, const BridgeGame &game) {
    QVariantMap map = buildGameMap(game);
    QMetaObject::invokeMethod(this, [this, index, map]() {
        if (index < 0 || index >= m_gameList.size()) return;
        m_gameList[index] = map;
        invalidateGameIndex();
        updateWatchRunning();
        if (!m_launchingGames.isEmpty() || !m_playRunning.isEmpty())
            emit launchStateChanged();
        scheduleArtNotify();
    }, Qt::QueuedConnection);
}

void VortexBridge::scheduleArtNotify() {
    if (!m_artNotifyTimer) {
        m_artNotifyTimer = new QTimer(this);
        m_artNotifyTimer->setSingleShot(true);
        m_artNotifyTimer->setInterval(250);
        connect(m_artNotifyTimer, &QTimer::timeout, this, [this]() {
            ++m_artRevision;
            emit artRevisionChanged();
        });
    }
    if (!m_artNotifyTimer->isActive())
        m_artNotifyTimer->start();
}

void VortexBridge::setScanProgress(bool active, const QString &phase, int done,
                                   int total) {
    if (m_scanActive == active && m_scanPhase == phase &&
        m_scanDone == done && m_scanTotal == total)
        return;

    m_scanActive = active;
    m_scanPhase  = phase;
    m_scanDone   = done;
    m_scanTotal  = total;
    emit scanProgressChanged();
}

// Callable from the scan thread; marshals onto the main thread.
void VortexBridge::reportScanProgress(const QString &phase, int done, int total) {
    QMetaObject::invokeMethod(this, [this, phase, done, total]() {
        setScanProgress(true, phase, done, total);
    }, Qt::QueuedConnection);
}

// First occurrence wins for both keys, as the linear scans these replace did.
void VortexBridge::ensureGameIndex() const {
    if (m_gameIndexValid)
        return;
    m_rowByInstallDir.clear();
    m_rowByName.clear();
    m_rowByInstallDir.reserve(m_gameList.size());
    m_rowByName.reserve(m_gameList.size());
    for (int i = 0; i < m_gameList.size(); ++i) {
        const QVariantMap map = m_gameList[i].toMap();
        const QString dir = map.value("installDir").toString();
        if (!dir.isEmpty() && !m_rowByInstallDir.contains(dir))
            m_rowByInstallDir.insert(dir, i);
        const QString name = map.value("name").toString();
        if (!m_rowByName.contains(name))
            m_rowByName.insert(name, i);
    }
    m_gameIndexValid = true;
}

QSize VortexBridge::decodeSize(QString source, qreal width, qreal height,
                               bool crop, qreal dpr) const {
    const QSize natural(-1, -1);
    const QUrl url(source);
    if (!url.isLocalFile() || width <= 0 || height <= 0 || dpr <= 0)
        return natural;

    const QSize original = QImageReader(url.toLocalFile()).size();
    if (original.isEmpty())
        return natural;

    const qreal rw = width * dpr / original.width();
    const qreal rh = height * dpr / original.height();
    const qreal ratio = crop ? qMax(rw, rh) : qMin(rw, rh);
    if (ratio >= 1.0)
        return natural;

    // Both sides at the one ratio, so Qt's own fit/crop arithmetic lands on
    // exactly this size. Logical, since Qt multiplies sourceSize by the dpr;
    // rounded up so the decode never comes out a pixel short of the box.
    return QSize(qCeil(original.width() * ratio / dpr),
                 qCeil(original.height() * ratio / dpr));
}

QVariantMap VortexBridge::gameDetailsFor(QString name) const {
    ensureGameIndex();
    const auto found = m_rowByName.constFind(name);
    if (found == m_rowByName.constEnd() || *found >= m_gameList.size())
        return {};
    return m_gameList[*found].toMap();
}

qreal VortexBridge::usableScreenBottom(qreal x, qreal y) const {
    const QScreen* screen = QGuiApplication::screenAt(QPoint(qRound(x), qRound(y)));
    if (!screen) screen = QGuiApplication::primaryScreen();
    if (!screen) return 1e6;
    const QRect usable = screen->availableGeometry();
    return usable.y() + usable.height();
}

// Keyed on install directory, which -- unlike the title -- is decided in pass 1
// and never changes afterwards. Delegates hold the pass-1 snapshot of a row
// (the grid is deliberately not rebuilt when artwork lands, see updateGameRow),
// so a lookup by modelData.name misses for every local game whose folder name
// differs from the canonical IGDB title the resolve pass swaps in.
QVariantMap VortexBridge::gameDetailsForInstallDir(QString installDir) const {
    if (installDir.isEmpty())
        return {};

    ensureGameIndex();
    const auto found = m_rowByInstallDir.constFind(installDir);
    if (found == m_rowByInstallDir.constEnd() || *found >= m_gameList.size())
        return {};
    return m_gameList[*found].toMap();
}

// Append one feedback event as NDJSON.
//
// The launcher links only Qt and winhttp â€” there is no libpq here â€” so C++
// writes a line-delimited log and sync_local_data.py folds it into
// recommendation_events on its next run. Keeping every database access on the
// Python side matches how the rest of the analytics pipeline already works.
void VortexBridge::appendFeedbackEvent(const QVariantMap &fields) {
    QJsonObject object = QJsonObject::fromVariantMap(fields);
    object["at"] = QDateTime::currentDateTime().toString(Qt::ISODate);

    const fs::path path = analyticsDir(m_baseDir) / "feedback_events.log";
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);

    QFile file(pathToQString(path));
    if (!file.open(QIODevice::Append | QIODevice::Text))
        return;
    file.write(QJsonDocument(object).toJson(QJsonDocument::Compact));
    file.write("\n");
}

// Comma-joined labels, or "Unknown" for an empty set -- matching what
// buildGameMap() writes into the game map, so the log and the UI agree.
static std::string joinLabels(const std::vector<std::string> &labels) {
    if (labels.empty()) return "Unknown";
    std::string out;
    for (size_t i = 0; i < labels.size(); ++i) {
        if (i) out += ", ";
        out += labels[i];
    }
    return out;
}

void VortexBridge::logGameClick(QString name, QString genres, QString tags) {
    // Previously this only printed to stdout â€” including a line claiming the
    // genres were "being utilized for model training", which nothing read.
    appendFeedbackEvent({
        { "event_type", "click" },
        { "name", name },
        { "origin", "Library" },
        { "genres", genres },
        { "tags", tags },
    });

    logGameProfile(name);
}

// Everything Vortex knows about one game, printed when its profile opens.
//
// Split deliberately across the two sides. This half runs from memory and
// appears instantly, so a profile still explains itself with no database, no
// network and no interpreter. The Python half that follows adds the one thing
// the C++ cannot reach: keywords live only in the IGDB catalog table, and
// GameMetadata has no field for them.
void VortexBridge::logGameProfile(const QString &name) {
    const BridgeGame *found = nullptr;
    for (const BridgeGame &bg : m_internalGames) {
        if (QString::fromStdString(bg.name) == name) {
            found = &bg;
            break;
        }
    }

    const QVariantMap map = gameDetailsFor(name);

    vlog::phase("Game profile: " + name.toStdString());

    if (!found) {
        // Unowned discovery picks are not in m_internalGames; the recommender
        // carries their details instead, so say which case this is rather than
        // printing a half-empty block.
        vlog::line("Profile", "not in the local library (a Discover pick); "
                              "details come from the recommendation itself");
    } else {
        vlog::line("Profile", "source      " + found->source +
                              (found->appid > 0
                                   ? "  (appid " + std::to_string(found->appid) + ")"
                                   : ""));
        vlog::line("Profile", "developer   " +
                              map.value("developer").toString().toStdString());

        const double rating = map.value("rating").toDouble();
        vlog::line("Profile", "rating      " +
                              (rating > 0.0 ? QString::number(rating, 'f', 1).toStdString()
                                            : std::string("n/a")));
        vlog::line("Profile", "time to beat " +
                              map.value("timeToBeat").toString().toStdString());
        vlog::line("Profile", "playtime    " +
                              map.value("playtime").toString().toStdString() +
                              "   last played " +
                              map.value("lastPlayed").toString().toStdString());
        vlog::line("Profile", std::string("favourite   ") +
                              (map.value("status").toDouble() > 0.0 ? "yes" : "no"));

        if (!found->installDir.empty())
            vlog::line("Profile", "installed   " + found->installDir.string());

        // Themes and game modes are in GameMetadata but were never copied into
        // the game map, so read them straight from the cache rather than
        // widening the map for a logging feature.
        if (found->igdb_id > 0) {
            const GameMetadata meta = get_game_metadata(found->igdb_id);
            vlog::line("Profile", "genres      " + joinLabels(meta.main_genres));
            vlog::line("Profile", "tags        " + joinLabels(meta.all_genres));
            vlog::line("Profile", "themes      " + joinLabels(meta.themes));
            vlog::line("Profile", "game modes  " + joinLabels(meta.game_modes));
        } else {
            vlog::line("Profile", "no IGDB match, so no genres, themes or "
                                  "game modes are known for this game");
        }
    }

    // Keywords, and the authoritative label set the recommender actually uses.
    explainGameToLog(name, QStringList{ "--labels" });
}

void VortexBridge::logRecommendationClick(QString name, int rank) {
    appendFeedbackEvent({
        { "event_type", "click" },
        { "name", name },
        { "origin", "Recommendations" },
        { "rank", rank },
    });

    explainGameToLog(name);
}

// Print the full per-mood breakdown for one game to the console and the log.
//
// Diagnostics only: it must never delay the click or block the launch that
// usually follows, so it runs detached and every failure is swallowed after
// being logged. Spawning an interpreter costs about a second, which is exactly
// why this is not on the UI thread.
void VortexBridge::explainGameToLog(const QString &name,
                                    const QStringList &extraArgs) {
    const std::optional<fs::path> scriptPath =
        existingPath(analyticsDir(m_baseDir) / "explain_game.py");
    if (!scriptPath) return;

    const fs::path script = *scriptPath;

    QThread *thread = QThread::create([script, name, extraArgs]() {
        QString details;
        QString output;
        const bool ok = runPythonScript(script, &details, &output,
                                        QStringList{ name } + extraArgs, 60000);

        if (!ok) {
            vlog::line("Explain", "could not explain " + name.toStdString() +
                                  ": " + details.toStdString());
            return;
        }

        // Printed as one block rather than line by line: another thread's
        // scan output would otherwise interleave through the middle of a
        // table that is only readable whole.
        vlog::line("Explain", "breakdown for " + name.toStdString());
        for (const QString &line : output.split('\n'))
            vlog::line("Explain", line.toStdString());
    });

    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
}

// Looks up the real path in m_internalGames, launches on a background thread,
// waits for the game to close while each run records itself (GameRun), then
// refreshes the list so the playtime display updates.
void VortexBridge::launchGameFrom(QString name, QString origin, QString installDir) {
    // A second press while the first launch is still going would start the
    // game twice and record two overlapping sessions.
    // Running however it was started: the button reads QUIT.
    if (launchingGames().contains(name) || runningGames().contains(name))
        return;

    // The ground truth the recommender never had: which surface produced this
    // launch. Without it, a game started from the Recommendations tab is
    // indistinguishable from one started from the library.
    appendFeedbackEvent({
        { "event_type", "launch" },
        { "name", name },
        { "origin", origin },
    });

    // Find game in internal list, by the card's own folder when it has one: the
    // same game installed twice is two cards with one title.
    BridgeGame found;
    bool ok = false;
    if (!installDir.isEmpty()) {
        const int index = uninstallIndex(name, installDir);
        if (index < 0) {
            vlog::item("Play", name.toStdString(), vlog::Status::Skipped,
                       "not in the library any more: " + installDir.toStdString());
            return;
        }
        found      = m_internalGames[index];
        found.name = name.toStdString();
        ok         = true;
    }
    for (const BridgeGame &bg : m_internalGames) {
        if (ok)
            break;
        if (QString::fromStdString(bg.name) == name) {
            found = bg;
            ok    = true;
            break;
        }
    }
    // A scan retitles the card before it hands over the rows launches are made
    // from, so a card pressed in between is found by its folder.
    if (!ok) {
        const QString shownDir = findGameByName(m_gameList, name).value("installDir").toString();
        for (const BridgeGame &bg : m_internalGames) {
            if (!shownDir.isEmpty()
                && QString::fromStdString(bg.installDir.string()).compare(shownDir, Qt::CaseInsensitive) == 0) {
                found      = bg;
                found.name = name.toStdString();
                ok         = true;
                break;
            }
        }
    }
    if (!ok) return;

    // A Switch game starts in an emulator, which has to be there first.
    SwitchEmulator switchEmu;
    if (found.source == "Switch") {
        const SwitchEmulator *emu =
            m_switch.emulator_for(switch_game_key(found.switchTitleId, found.gamePath));
        std::error_code ec;
        if (!emu || !fs::exists(emu->exe, ec)) {
            vlog::item("Play", found.name, vlog::Status::Skipped,
                       emu ? "its emulator is gone: " + emu->exe.u8string()
                           : std::string("no Switch emulator set up -- Settings > Emulators"));
            emit switchEmulatorMissing(name);
            return;
        }
        switchEmu = *emu;
    }
    // A 3DS game in Azahar, likewise.
    N3dsEmulator n3dsEmu;
    if (found.source == "3DS") {
        std::error_code ec;
        if (!m_n3ds.emulator || !fs::exists(m_n3ds.emulator->exe, ec)) {
            vlog::item("Play", found.name, vlog::Status::Skipped,
                       m_n3ds.emulator
                           ? "Azahar is gone: " + m_n3ds.emulator->exe.u8string()
                           : std::string("Azahar is not set up -- Settings > Emulators"));
            emit n3dsEmulatorMissing(name);
            return;
        }
        n3dsEmu = *m_n3ds.emulator;
    }
    // A DS game in melonDS, DeSmuME or a RetroArch core, likewise.
    DsEmulator dsEmu;
    if (found.source == "DS") {
        const DsEmulator *emu = m_ds.emulator_for(ds_game_key(found.gamePath));
        std::error_code ec;
        if (!emu || !fs::exists(emu->exe, ec)
            || (emu->kind == DsKind::RetroArch && !fs::exists(emu->core, ec))) {
            vlog::item("Play", found.name, vlog::Status::Skipped,
                       !emu ? std::string("no DS emulator set up -- Settings > Emulators")
                       : !fs::exists(emu->exe, ec)
                           ? "its emulator is gone: " + emu->exe.u8string()
                           : "its RetroArch core is gone: " + emu->core.u8string());
            emit dsEmulatorMissing(name);
            return;
        }
        dsEmu = *emu;
    }
    // A PS2 game in PCSX2 or RetroArch's PS2 core, likewise.
    Ps2Emulator ps2Emu;
    if (found.source == "PS2") {
        const Ps2Emulator *emu = m_ps2.emulator_for(ps2_game_key(found.gamePath));
        std::error_code ec;
        if (!emu || !fs::exists(emu->exe, ec)
            || (emu->kind == Ps2Kind::RetroArch && !fs::exists(emu->core, ec))) {
            vlog::item("Play", found.name, vlog::Status::Skipped,
                       !emu ? std::string("no PS2 emulator set up -- Settings > Emulators")
                       : !fs::exists(emu->exe, ec)
                           ? "its emulator is gone: " + emu->exe.u8string()
                           : "its RetroArch core is gone: " + emu->core.u8string());
            emit ps2EmulatorMissing(name);
            return;
        }
        ps2Emu = *emu;
    }
    // A PS1 game in DuckStation or a RetroArch PS1 core, likewise.
    Ps1Emulator ps1Emu;
    if (found.source == "PS1") {
        const Ps1Emulator *emu = m_ps1.emulator_for(ps1_game_key(found.gamePath));
        std::error_code ec;
        if (!emu || !fs::exists(emu->exe, ec)
            || (emu->kind == Ps1Kind::RetroArch && !fs::exists(emu->core, ec))) {
            vlog::item("Play", found.name, vlog::Status::Skipped,
                       !emu ? std::string("no PS1 emulator set up -- Settings > Emulators")
                       : !fs::exists(emu->exe, ec)
                           ? "its emulator is gone: " + emu->exe.u8string()
                           : "its RetroArch core is gone: " + emu->core.u8string());
            emit ps1EmulatorMissing(name);
            return;
        }
        ps1Emu = *emu;
    }
    // An N64 game in Gopher64 or a RetroArch N64 core, likewise.
    N64Emulator n64Emu;
    if (found.source == "N64") {
        const N64Emulator *emu = m_n64.emulator_for(n64_game_key(found.gamePath));
        std::error_code ec;
        if (!emu || !fs::exists(emu->exe, ec)
            || (emu->kind == N64Kind::RetroArch && !fs::exists(emu->core, ec))) {
            vlog::item("Play", found.name, vlog::Status::Skipped,
                       !emu ? std::string("no N64 emulator set up -- Settings > Emulators")
                       : !fs::exists(emu->exe, ec)
                           ? "its emulator is gone: " + emu->exe.u8string()
                           : "its RetroArch core is gone: " + emu->core.u8string());
            emit n64EmulatorMissing(name);
            return;
        }
        n64Emu = *emu;
    }
    // An NES game in Mesen or a RetroArch NES core, likewise.
    NesEmulator nesEmu;
    if (found.source == "NES") {
        const NesEmulator *emu = m_nes.emulator_for(nes_game_key(found.gamePath));
        std::error_code ec;
        if (!emu || !fs::exists(emu->exe, ec)
            || (emu->kind == NesKind::RetroArch && !fs::exists(emu->core, ec))) {
            vlog::item("Play", found.name, vlog::Status::Skipped,
                       !emu ? std::string("no NES emulator set up -- Settings > Emulators")
                       : !fs::exists(emu->exe, ec)
                           ? "its emulator is gone: " + emu->exe.u8string()
                           : "its RetroArch core is gone: " + emu->core.u8string());
            emit nesEmulatorMissing(name);
            return;
        }
        nesEmu = *emu;
    }

    // An Atari 2600 game in Stella or RetroArch's Stella core, likewise.
    A2600Emulator a2600Emu;
    if (found.source == "Atari 2600") {
        const A2600Emulator *emu = m_a2600.emulator_for(a2600_game_key(found.gamePath));
        std::error_code ec;
        if (!emu || !fs::exists(emu->exe, ec)
            || (emu->kind == A2600Kind::RetroArch && !fs::exists(emu->core, ec))) {
            vlog::item("Play", found.name, vlog::Status::Skipped,
                       !emu ? std::string("no Atari 2600 emulator set up -- Settings > Emulators")
                       : !fs::exists(emu->exe, ec)
                           ? "its emulator is gone: " + emu->exe.u8string()
                           : "its RetroArch core is gone: " + emu->core.u8string());
            emit a2600EmulatorMissing(name);
            return;
        }
        a2600Emu = *emu;
    }

    // An Atari 5200 game in Altirra or RetroArch's a5200 core, likewise.
    A5200Emulator a5200Emu;
    if (found.source == "Atari 5200") {
        const A5200Emulator *emu = m_a5200.emulator_for(a5200_game_key(found.gamePath));
        std::error_code ec;
        if (!emu || !fs::exists(emu->exe, ec)
            || (emu->kind == A5200Kind::RetroArch && !fs::exists(emu->core, ec))) {
            vlog::item("Play", found.name, vlog::Status::Skipped,
                       !emu ? std::string("no Atari 5200 emulator set up -- Settings > Emulators")
                       : !fs::exists(emu->exe, ec)
                           ? "its emulator is gone: " + emu->exe.u8string()
                           : "its RetroArch core is gone: " + emu->core.u8string());
            emit a5200EmulatorMissing(name);
            return;
        }
        a5200Emu = *emu;
    }

    // An Atari 7800 game in A7800 or RetroArch's ProSystem core, likewise.
    A7800Emulator a7800Emu;
    if (found.source == "Atari 7800") {
        const A7800Emulator *emu = m_a7800.emulator_for(a7800_game_key(found.gamePath));
        std::error_code ec;
        if (!emu || !fs::exists(emu->exe, ec)
            || (emu->kind == A7800Kind::RetroArch && !fs::exists(emu->core, ec))) {
            vlog::item("Play", found.name, vlog::Status::Skipped,
                       !emu ? std::string("no Atari 7800 emulator set up -- Settings > Emulators")
                       : !fs::exists(emu->exe, ec)
                           ? "its emulator is gone: " + emu->exe.u8string()
                           : "its RetroArch core is gone: " + emu->core.u8string());
            emit a7800EmulatorMissing(name);
            return;
        }
        a7800Emu = *emu;
    }

    // An Atari Jaguar game in BigPEmu or RetroArch's Virtual Jaguar core, likewise.
    JaguarEmulator jaguarEmu;
    JaguarLaunch jaguarLaunch;
    if (found.source == "Atari Jaguar") {
        const JaguarEmulator *emu = m_jaguar.emulator_for(jaguar_game_key(found.gamePath));
        std::error_code ec;
        if (!emu || !fs::exists(emu->exe, ec)
            || (emu->kind == JaguarKind::RetroArch && !fs::exists(emu->core, ec))) {
            vlog::item("Play", found.name, vlog::Status::Skipped,
                       !emu ? std::string("no Atari Jaguar emulator set up -- Settings > Emulators")
                       : !fs::exists(emu->exe, ec)
                           ? "its emulator is gone: " + emu->exe.u8string()
                           : "its RetroArch core is gone: " + emu->core.u8string());
            emit jaguarEmulatorMissing(name);
            return;
        }
        jaguarEmu = *emu;
        // It may need a copy of the ROM, or not play this game at all
        // (jaguar_launch); not when it is already up, which is only timed.
        if (!is_jaguar_game_running(jaguarRefOf(found))) {
            jaguarLaunch = jaguar_launch(jaguarEmu, found.gamePath);
            if (!jaguarLaunch.note.empty())
                vlog::line("Atari Jaguar", jaguarLaunch.note);
            if (!jaguarLaunch.error.empty()) {
                vlog::item("Play", found.name, vlog::Status::Skipped, jaguarLaunch.error);
                emit jaguarLaunchBlocked(name, QString::fromStdString(jaguarLaunch.error));
                return;
            }
        }
    }

    // A Genesis, 32X or Sega CD game in BlastEm, ares, Kega Fusion or a
    // RetroArch core. Its emulator may need a copy of the ROM, a .cue put right
    // or a BIOS first (genesis_launch); not when the game is already up, which
    // is only timed.
    GenesisEmulator genesisEmu;
    GenesisLaunch genesisLaunch;
    if (is_sega_source(found.source)) {
        const SegaConsole console = sega_console_of(found.source);
        const GenesisEmulator *emu =
            m_genesis.emulator_for(genesis_game_key(found.gamePath), console);
        std::error_code ec;
        if (!emu || !fs::exists(emu->exe, ec)
            || (emu->kind == GenesisKind::RetroArch && !fs::exists(emu->core, ec))) {
            vlog::item("Play", found.name, vlog::Status::Skipped,
                       !emu ? "no " + found.source + " emulator set up -- Settings > Emulators"
                       : !fs::exists(emu->exe, ec)
                           ? "its emulator is gone: " + emu->exe.u8string()
                           : "its RetroArch core is gone: " + emu->core.u8string());
            emit genesisEmulatorMissing(name, QString::fromStdString(found.source));
            return;
        }
        genesisEmu = *emu;
        if (!is_genesis_game_running(genesisRefOf(found))) {
            genesisLaunch = genesis_launch(genesisEmu, console, found.gamePath);
            for (const std::string &note : genesisLaunch.notes)
                vlog::line(found.source, note);
            if (!genesisLaunch.error.empty()) {
                vlog::item("Play", found.name, vlog::Status::Skipped, genesisLaunch.error);
                emit genesisLaunchBlocked(name, QString::fromStdString(genesisLaunch.error));
                return;
            }
        }
    }

    // A Saturn game in Ymir, YabaSanshiro, Mednafen or a RetroArch core. It may
    // need its .cue put right or a BIOS first (saturn_launch); not when it is
    // already up, which is only timed.
    SaturnEmulator saturnEmu;
    SaturnLaunch saturnLaunch;
    if (found.source == "Saturn") {
        const SaturnEmulator *emu = m_saturn.emulator_for(saturn_game_key(found.gamePath));
        std::error_code ec;
        if (!emu || !fs::exists(emu->exe, ec)
            || (emu->kind == SaturnKind::RetroArch && !fs::exists(emu->core, ec))) {
            vlog::item("Play", found.name, vlog::Status::Skipped,
                       !emu ? std::string("no Saturn emulator set up -- Settings > Emulators")
                       : !fs::exists(emu->exe, ec)
                           ? "its emulator is gone: " + emu->exe.u8string()
                           : "its RetroArch core is gone: " + emu->core.u8string());
            emit saturnEmulatorMissing(name);
            return;
        }
        saturnEmu = *emu;
        if (!is_saturn_game_running(saturnRefOf(found))) {
            saturnLaunch = saturn_launch(saturnEmu, found.gamePath);
            for (const std::string &note : saturnLaunch.notes)
                vlog::line("Saturn", note);
            if (!saturnLaunch.error.empty()) {
                vlog::item("Play", found.name, vlog::Status::Skipped, saturnLaunch.error);
                emit saturnLaunchBlocked(name, QString::fromStdString(saturnLaunch.error));
                return;
            }
        }
    }

    // A Dreamcast game in Flycast or RetroArch's Flycast core. It may need its
    // .cue put right first (dreamcast_launch); not when it is already up, which
    // is only timed.
    DreamcastEmulator dreamcastEmu;
    DreamcastLaunch dreamcastLaunch;
    if (found.source == "Dreamcast") {
        const DreamcastEmulator *emu = m_dreamcast.emulator_for(dreamcast_game_key(found.gamePath));
        std::error_code ec;
        if (!emu || !fs::exists(emu->exe, ec)
            || (emu->kind == DreamcastKind::RetroArch && !fs::exists(emu->core, ec))) {
            vlog::item("Play", found.name, vlog::Status::Skipped,
                       !emu ? std::string("no Dreamcast emulator set up -- Settings > Emulators")
                       : !fs::exists(emu->exe, ec)
                           ? "its emulator is gone: " + emu->exe.u8string()
                           : "its RetroArch core is gone: " + emu->core.u8string());
            emit dreamcastEmulatorMissing(name);
            return;
        }
        dreamcastEmu = *emu;
        if (!is_dreamcast_game_running(dreamcastRefOf(found))) {
            dreamcastLaunch = dreamcast_launch(dreamcastEmu, found.gamePath);
            for (const std::string &note : dreamcastLaunch.notes)
                vlog::line("Dreamcast", note);
            if (!dreamcastLaunch.error.empty()) {
                vlog::item("Play", found.name, vlog::Status::Skipped, dreamcastLaunch.error);
                emit dreamcastLaunchBlocked(name, QString::fromStdString(dreamcastLaunch.error));
                return;
            }
        }
    }

    // A CD-i game in openCDi or a RetroArch core. It may need its .cue put right
    // or a BIOS first (cdi_launch); not when it is already up, which is only
    // timed.
    CdiEmulator cdiEmu;
    CdiLaunch cdiLaunch;
    if (found.source == "CD-i") {
        const CdiEmulator *emu = m_cdi.emulator_for(cdi_game_key(found.gamePath));
        std::error_code ec;
        if (!emu || !fs::exists(emu->exe, ec)
            || (emu->kind == CdiKind::RetroArch && !fs::exists(emu->core, ec))) {
            vlog::item("Play", found.name, vlog::Status::Skipped,
                       !emu ? std::string("no CD-i emulator set up -- Settings > Emulators")
                       : !fs::exists(emu->exe, ec)
                           ? "its emulator is gone: " + emu->exe.u8string()
                           : "its RetroArch core is gone: " + emu->core.u8string());
            emit cdiEmulatorMissing(name);
            return;
        }
        cdiEmu = *emu;
        if (!is_cdi_game_running(cdiRefOf(found))) {
            cdiLaunch = cdi_launch(cdiEmu, found.gamePath);
            for (const std::string &note : cdiLaunch.notes)
                vlog::line("CD-i", note);
            if (!cdiLaunch.error.empty()) {
                vlog::item("Play", found.name, vlog::Status::Skipped, cdiLaunch.error);
                emit cdiLaunchBlocked(name, QString::fromStdString(cdiLaunch.error));
                return;
            }
        }
    }

    // An SNES game in Snes9x, bsnes, Mesen or a RetroArch SNES core, likewise.
    SnesEmulator snesEmu;
    if (found.source == "SNES") {
        const SnesEmulator *emu = m_snes.emulator_for(snes_game_key(found.gamePath));
        std::error_code ec;
        if (!emu || !fs::exists(emu->exe, ec)
            || (emu->kind == SnesKind::RetroArch && !fs::exists(emu->core, ec))) {
            vlog::item("Play", found.name, vlog::Status::Skipped,
                       !emu ? std::string("no SNES emulator set up -- Settings > Emulators")
                       : !fs::exists(emu->exe, ec)
                           ? "its emulator is gone: " + emu->exe.u8string()
                           : "its RetroArch core is gone: " + emu->core.u8string());
            emit snesEmulatorMissing(name);
            return;
        }
        snesEmu = *emu;
    }

    // A Game Boy or GBA game in mGBA, SameBoy, Mesen or a RetroArch Game Boy
    // core, likewise -- one that plays its model.
    GbEmulator gbEmu;
    if (found.source == "Game Boy" || found.source == "GBA") {
        const GbModel model = found.source == "GBA" ? GbModel::GBA : GbModel::GB;
        const GbEmulator *emu = m_gb.emulator_for(gb_game_key(found.gamePath), model);
        std::error_code ec;
        if (!emu || !fs::exists(emu->exe, ec)
            || (emu->kind == GbKind::RetroArch && !fs::exists(emu->core, ec))) {
            vlog::item("Play", found.name, vlog::Status::Skipped,
                       !emu ? "no " + found.source + " emulator set up -- Settings > Emulators"
                       : !fs::exists(emu->exe, ec)
                           ? "its emulator is gone: " + emu->exe.u8string()
                           : "its RetroArch core is gone: " + emu->core.u8string());
            emit gbEmulatorMissing(name, model == GbModel::GBA);
            return;
        }
        gbEmu = *emu;
    }

    // A GameCube game in Dolphin or RetroArch's Dolphin core, likewise.
    GcEmulator gcEmu;
    if (found.source == "GameCube") {
        const GcEmulator *emu = m_gc.emulator_for(gc_game_key(found.gamePath));
        std::error_code ec;
        if (!emu || !fs::exists(emu->exe, ec)
            || (emu->kind == GcKind::RetroArch && !fs::exists(emu->core, ec))) {
            vlog::item("Play", found.name, vlog::Status::Skipped,
                       !emu ? std::string("no GameCube emulator set up -- Settings > Emulators")
                       : !fs::exists(emu->exe, ec)
                           ? "its emulator is gone: " + emu->exe.u8string()
                           : "its RetroArch core is gone: " + emu->core.u8string());
            emit gcEmulatorMissing(name);
            return;
        }
        if (!gc_core_files_present(*emu))
            vlog::line("Play", "RetroArch's Dolphin core has no dolphin-emu\\Sys in its system "
                               "folder -- the game may not boot");
        gcEmu = *emu;
    }

    // A Wii game in Dolphin, likewise.
    WiiEmulator wiiEmu;
    if (found.source == "Wii") {
        const WiiEmulator *emu = m_wii.emulator_for();
        std::error_code ec;
        if (!emu || !fs::exists(emu->exe, ec)) {
            vlog::item("Play", found.name, vlog::Status::Skipped,
                       !emu ? std::string("no Wii emulator set up -- Settings > Emulators")
                            : "its emulator is gone: " + emu->exe.u8string());
            emit wiiEmulatorMissing(name);
            return;
        }
        wiiEmu = *emu;
    }

    // A Wii U game in Cemu, likewise.
    WiiUEmulator wiiuEmu;
    if (found.source == "Wii U") {
        const WiiUEmulator *emu = m_wiiu.emulator_for();
        std::error_code ec;
        if (!emu || !fs::exists(emu->exe, ec)) {
            vlog::item("Play", found.name, vlog::Status::Skipped,
                       !emu ? std::string("no Wii U emulator set up -- Settings > Emulators")
                            : "its emulator is gone: " + emu->exe.u8string());
            emit wiiuEmulatorMissing(name);
            return;
        }
        wiiuEmu = *emu;
    }

    // An Xbox game in xemu, likewise.
    XboxEmulator xboxEmu;
    if (found.source == "Xbox") {
        std::error_code ec;
        if (!m_xbox.emulator || !fs::exists(m_xbox.emulator->exe, ec)) {
            vlog::item("Play", found.name, vlog::Status::Skipped,
                       m_xbox.emulator
                           ? "xemu is gone: " + m_xbox.emulator->exe.u8string()
                           : std::string("xemu is not set up -- Settings > Emulators"));
            emit xboxEmulatorMissing(name);
            return;
        }
        xboxEmu = *m_xbox.emulator;
    }

    // An Xbox 360 game in Xenia, started through Xenia Manager when Xenia sits
    // in one: added to its list first when it is not there yet. Neither when
    // the game is already up, which is only timed.
    Xbox360Emulator x360Emu;
    Xbox360Launch x360Launch;
    if (found.source == "Xbox 360") {
        std::error_code ec;
        if (!m_x360.emulator || !fs::exists(m_x360.emulator->exe, ec)) {
            vlog::item("Play", found.name, vlog::Status::Skipped,
                       m_x360.emulator
                           ? "Xenia is gone: " + m_x360.emulator->exe.u8string()
                           : std::string("Xenia is not set up -- Settings > Emulators"));
            emit xbox360EmulatorMissing(name);
            return;
        }
        x360Emu = *m_x360.emulator;
        if (is_xbox360_game_running(x360RefOf(found))) {
            x360Launch.ok    = true;
            x360Launch.exe   = x360Emu.exe;
            x360Launch.route = "the Xenia already running it";
        } else {
            x360Launch = xbox360_launch(x360Emu, found.gamePath, found.x360TitleId, found.name);
        }
        if (!x360Launch.ok) {
            vlog::item("Play", found.name, vlog::Status::Skipped,
                       "could not add it to Xenia Manager's list: " + x360Launch.why);
            emit xbox360LaunchBlocked(name, QString::fromStdString(x360Launch.why));
            return;
        }
        if (x360Launch.added)
            vlog::line("Xbox 360", "added " + found.name + " to Xenia Manager's list as " +
                                   x360Launch.route.substr(std::string("Xenia Manager ").size()) +
                                   " (" + found.gamePath.u8string() + ")");
    }

    // A PS3 game in RPCS3, likewise.
    Ps3Emulator ps3Emu;
    if (found.source == "PS3") {
        std::error_code ec;
        if (!m_ps3.emulator || !fs::exists(m_ps3.emulator->exe, ec)) {
            vlog::item("Play", found.name, vlog::Status::Skipped,
                       m_ps3.emulator
                           ? "RPCS3 is gone: " + m_ps3.emulator->exe.u8string()
                           : std::string("RPCS3 is not set up -- Settings > Emulators"));
            emit ps3EmulatorMissing(name);
            return;
        }
        ps3Emu = *m_ps3.emulator;
    }
    // A PS4 game in shadPS4: for a QtLauncher, in the version selected in it now.
    Ps4Core ps4Core;
    if (found.source == "PS4") {
        const std::optional<Ps4Core> core =
            m_ps4.emulator ? resolve_ps4_core(*m_ps4.emulator) : std::nullopt;
        if (!core) {
            std::error_code ec;
            vlog::item("Play", found.name, vlog::Status::Skipped,
                       !m_ps4.emulator ? std::string("shadPS4 is not set up -- Settings > Emulators")
                       : fs::exists(m_ps4.emulator->exe, ec)
                           ? "no shadPS4 version is installed in " + m_ps4.emulator->exe.u8string()
                           : "shadPS4 is gone: " + m_ps4.emulator->exe.u8string());
            emit ps4EmulatorMissing(name);
            return;
        }
        ps4Core = *core;
        refreshPs4Version();
    }
    // A PS Vita game in Vita3K, likewise.
    VitaEmulator vitaEmu;
    if (found.source == "PS Vita") {
        std::error_code ec;
        if (!m_vita.emulator || !fs::exists(m_vita.emulator->exe, ec)) {
            vlog::item("Play", found.name, vlog::Status::Skipped,
                       m_vita.emulator
                           ? "Vita3K is gone: " + m_vita.emulator->exe.u8string()
                           : std::string("Vita3K is not set up -- Settings > Emulators"));
            emit vitaEmulatorMissing(name);
            return;
        }
        vitaEmu = *m_vita.emulator;
    }
    // A PSP game in PPSSPP or RetroArch's PPSSPP core, as for PS1.
    PspEmulator pspEmu;
    if (found.source == "PSP") {
        const PspEmulator *emu = m_psp.emulator_for(psp_game_key(found.gamePath));
        std::error_code ec;
        if (!emu || !fs::exists(emu->exe, ec)
            || (emu->kind == PspKind::RetroArch && !fs::exists(emu->core, ec))) {
            vlog::item("Play", found.name, vlog::Status::Skipped,
                       !emu ? std::string("no PSP emulator set up -- Settings > Emulators")
                       : !fs::exists(emu->exe, ec)
                           ? "its emulator is gone: " + emu->exe.u8string()
                           : "its RetroArch core is gone: " + emu->core.u8string());
            emit pspEmulatorMissing(name);
            return;
        }
        pspEmu = *emu;
    }

    std::string ptKey = makePtKey(found);
    // Mid-scan the row still has its folder's name and key. The saved library
    // has those the last scan resolved, which are what the time is filed under.
    if (!m_libraryResolved) {
        for (const WatchTarget &saved : read_watch_targets()) {
            if (QString::fromStdString(saved.installDir.u8string())
                    .compare(QString::fromStdString(found.installDir.u8string()),
                             Qt::CaseInsensitive) == 0) {
                ptKey      = saved.key;
                found.name = saved.name;
                break;
            }
        }
    }

    vlog::phase("Play session");
    vlog::line("Play", "launching " + found.name + " (" + found.source +
                       ", from " + origin.toStdString() + ") in " +
                       found.installDir.u8string());

    m_launchDirs[name] = QString::fromStdString(found.installDir.u8string());
    const QString playDir = m_launchDirs[name].toLower();
    m_playKeys[playDir] = QString::fromStdString(ptKey);
    if (!m_libraryResolved) {
        std::lock_guard<std::mutex> lock(m_scanPlayMutex);
        m_scanPlayKeys.insert(QString::fromStdString(ptKey));
    }
    setLaunchState(name, true, false);
    const auto markRunning = [this, name]() {
        QMetaObject::invokeMethod(this, [this, name]() {
            setLaunchState(name, false, true);
        }, Qt::QueuedConnection);
    };

    const std::shared_ptr<LibraryWatch> watch = m_watch;
    QThread *thread = QThread::create([this, watch, found, ptKey, name, markRunning, playDir,
                                       switchEmu, n3dsEmu, dsEmu, ps2Emu, ps1Emu, n64Emu,
                                       nesEmu, snesEmu, a2600Emu, a5200Emu, a7800Emu, jaguarEmu, jaguarLaunch, genesisEmu, genesisLaunch, saturnEmu, saturnLaunch, dreamcastEmu, dreamcastLaunch, cdiEmu, cdiLaunch, gbEmu, gcEmu, wiiEmu, xboxEmu, x360Emu, x360Launch,
                                       ps3Emu, ps4Core, pspEmu, vitaEmu, wiiuEmu]() {
        // This thread times the game from here; the watch leaves it alone until
        // the last run is recorded.
        struct Claim {
            std::shared_ptr<LibraryWatch> watch;
            std::string key;
            fs::path dir;
            Claim(std::shared_ptr<LibraryWatch> w, std::string k, fs::path d)
                : watch(std::move(w)), key(std::move(k)), dir(std::move(d)) { watch->claim(key, dir); }
            ~Claim() { watch->release(key, dir); }
        } claim(watch, ptKey, found.installDir);

        // Each run checkpoints while it is up and is recorded as it ends, so
        // neither a crash nor closing Vortex while the game's launcher is still
        // open can lose it (tray_sessions.txt).
        PlayTrackingScope tracking({ ptKey, found.name, [this, ptKey](const PlaySegment &) {
            QMetaObject::invokeMethod(this, [this, ptKey]() {
                queueRecordedRefresh({ QString::fromStdString(ptKey) }, true);
            }, Qt::QueuedConnection);
        } });
        bool        played       = false;

        // Each stretch the game itself ran. Steam yields at most one; a local
        // game started through its launcher can yield several, and the time
        // only the launcher was open is in none of them.
        std::vector<PlaySegment> segments;
        LocalSession local;

        if (found.source == "Switch") {
            SwitchGameRef ref;
            ref.titleId = found.switchTitleId;
            ref.names   = { found.name, found.scannedName,
                            switch_clean_name(found.gamePath.stem().u8string()) };
            ref.rom     = found.gamePath;
            local    = run_switch_session(switchEmu, found.gamePath, ref, markRunning);
            segments = local.segments;
        } else if (found.source == "3DS") {
            local    = run_n3ds_session(n3dsEmu, found.gamePath, n3dsRefOf(found), markRunning);
            segments = local.segments;
        } else if (found.source == "DS") {
            local    = run_ds_session(dsEmu, found.gamePath, dsRefOf(found), markRunning);
            segments = local.segments;
        } else if (found.source == "PS2") {
            local    = run_ps2_session(ps2Emu, found.gamePath, ps2RefOf(found), markRunning);
            segments = local.segments;
        } else if (found.source == "PS1") {
            local    = run_ps1_session(ps1Emu, found.gamePath, ps1RefOf(found), markRunning);
            segments = local.segments;
        } else if (found.source == "N64") {
            local    = run_n64_session(n64Emu, found.gamePath, n64RefOf(found), markRunning);
            segments = local.segments;
        } else if (found.source == "NES") {
            local    = run_nes_session(nesEmu, found.gamePath, nesRefOf(found), markRunning);
            segments = local.segments;
        } else if (found.source == "Atari 2600") {
            local    = run_a2600_session(a2600Emu, found.gamePath, a2600RefOf(found), markRunning);
            segments = local.segments;
        } else if (found.source == "Atari 5200") {
            local    = run_a5200_session(a5200Emu, found.gamePath, a5200RefOf(found), markRunning);
            segments = local.segments;
        } else if (found.source == "Atari 7800") {
            local    = run_a7800_session(a7800Emu, found.gamePath, a7800RefOf(found), markRunning);
            segments = local.segments;
        } else if (found.source == "Atari Jaguar") {
            local    = run_jaguar_session(jaguarEmu, jaguarLaunch.args, found.gamePath,
                                          jaguarRefOf(found), markRunning);
            segments = local.segments;
        } else if (is_sega_source(found.source)) {
            local    = run_genesis_session(found.source, genesisEmu, genesisLaunch.args,
                                           found.gamePath, genesisRefOf(found), markRunning);
            segments = local.segments;
        } else if (found.source == "Saturn") {
            local    = run_saturn_session(saturnEmu, saturnLaunch.args, found.gamePath,
                                          saturnRefOf(found), markRunning);
            segments = local.segments;
        } else if (found.source == "Dreamcast") {
            local    = run_dreamcast_session(dreamcastEmu, dreamcastLaunch.args, found.gamePath,
                                          dreamcastRefOf(found), markRunning);
            segments = local.segments;
        } else if (found.source == "CD-i") {
            local    = run_cdi_session(cdiEmu, cdiLaunch.args, found.gamePath,
                                          cdiRefOf(found), markRunning);
            segments = local.segments;
        } else if (found.source == "SNES") {
            local    = run_snes_session(snesEmu, found.gamePath, snesRefOf(found), markRunning);
            segments = local.segments;
        } else if (found.source == "Game Boy" || found.source == "GBA") {
            local    = run_gb_session(gbEmu, found.gamePath, gbRefOf(found), markRunning);
            segments = local.segments;
        } else if (found.source == "GameCube") {
            local    = run_gc_session(gcEmu, found.gamePath, gcRefOf(found), markRunning);
            segments = local.segments;
        } else if (found.source == "Wii") {
            local    = run_wii_session(wiiEmu, found.gamePath, wiiRefOf(found), markRunning);
            segments = local.segments;
        } else if (found.source == "Wii U") {
            local    = run_wiiu_session(wiiuEmu, found.gamePath, wiiuRefOf(found), markRunning);
            segments = local.segments;
        } else if (found.source == "Xbox") {
            local    = run_xbox_session(xboxEmu, found.gamePath, xboxRefOf(found), markRunning);
            segments = local.segments;
        } else if (found.source == "Xbox 360") {
            local    = run_xbox360_session(x360Emu, x360Launch, found.gamePath, x360RefOf(found),
                                           markRunning);
            segments = local.segments;
        } else if (found.source == "PS3") {
            local    = run_ps3_session(ps3Emu, found.gamePath, ps3RefOf(found), markRunning);
            segments = local.segments;
        } else if (found.source == "PS4") {
            local    = run_ps4_session(ps4Core, found.gamePath, ps4RefOf(found), markRunning);
            segments = local.segments;
        } else if (found.source == "PSP") {
            local    = run_psp_session(pspEmu, found.gamePath, pspRefOf(found), markRunning);
            segments = local.segments;
        } else if (found.source == "PS Vita") {
            local    = run_vita_session(vitaEmu, found.gamePath, vitaRefOf(found), markRunning);
            segments = local.segments;
        } else if (found.source == "Epic") {
            // Through Legendary when it manages the install, else through the
            // Epic Games Launcher -- never the exe, which needs Epic's sign-in.
            const EpicGame epic = epicGameOf(found);
            std::function<bool()> viaLegendary;
            if (found.epicViaLegendary)
                viaLegendary = [this, epic]() { return legendaryLaunch(epic); };
            local    = run_epic_session(epic, viaLegendary, markRunning);
            segments = local.segments;
        } else if (found.source == "Steam") {
            launch_steam_game_by_appid(found.appid);

            // Steam's protocol launch hands back no process to wait on, so the
            // session is observed: wait for the game to appear, then to go away.
            // Idle sampling belongs inside that call -- it must not start until
            // the game is actually up, or the wait for it counts as idle.
            PlaySegment seg;
            if (monitor_steam_session(found.appid, found.installDir,
                                      &seg.start, &seg.end,
                                      &seg.idleSeconds, markRunning))
                segments.push_back(seg);
        } else {
            // Blocks until the game and any launcher it came from have closed,
            // sampling idle per run itself. A game the EA app installed bounces
            // through the EA app when started directly, so it is launched there
            // and waited for instead, as is a Riot game through the Riot
            // Client; every other local game is untouched.
            RiotGame riot;
            EaGame ea;
            if (read_riot_install(found.installDir, riot))
                local = run_riot_session(riot, markRunning);
            else if (read_ea_install(found.installDir, ea))
                local = run_ea_session(ea.contentId, found.installDir,
                                       markRunning);
            else
                local = run_local_session(found.gamePath, found.installDir,
                                          markRunning);
            segments = local.segments;
        }
        played = !segments.empty();

        // The button goes back to PLAY now, not after the sync below, which
        // can take a few seconds and has nothing to do with the game.
        QMetaObject::invokeMethod(this, [this, name]() {
            setLaunchState(name, false, false);
        }, Qt::QueuedConnection);

        if (!played) {
            // Nothing downstream can change, and silence here is what makes
            // "I played it and nothing happened" unanswerable.
            std::string why;
            if (found.source == "Epic" && !local.started)
                why = "Epic did not accept the launch -- see [EpicLaunch] above";
            else if (found.source == "Switch" && !local.started)
                why = "could not start " + switchEmu.exe.filename().u8string();
            else if (found.source == "3DS" && !local.started)
                why = "could not start " + n3dsEmu.exe.filename().u8string();
            else if (found.source == "DS" && !local.started)
                why = "could not start " + dsEmu.exe.filename().u8string();
            else if (found.source == "PS2" && !local.started)
                why = "could not start " + ps2Emu.exe.filename().u8string();
            else if (found.source == "PS1" && !local.started)
                why = "could not start " + ps1Emu.exe.filename().u8string();
            else if (found.source == "N64" && !local.started)
                why = "could not start " + n64Emu.exe.filename().u8string();
            else if (found.source == "NES" && !local.started)
                why = "could not start " + nesEmu.exe.filename().u8string();
            else if (found.source == "Atari 2600" && !local.started)
                why = "could not start " + a2600Emu.exe.filename().u8string();
            else if (found.source == "Atari 5200" && !local.started)
                why = "could not start " + a5200Emu.exe.filename().u8string();
            else if (found.source == "Atari 7800" && !local.started)
                why = "could not start " + a7800Emu.exe.filename().u8string();
            else if (found.source == "Atari Jaguar" && !local.started)
                why = "could not start " + jaguarEmu.exe.filename().u8string();
            else if (is_sega_source(found.source) && !local.started)
                why = "could not start " + genesisEmu.exe.filename().u8string();
            else if (found.source == "Saturn" && !local.started)
                why = "could not start " + saturnEmu.exe.filename().u8string();
            else if (found.source == "Dreamcast" && !local.started)
                why = "could not start " + dreamcastEmu.exe.filename().u8string();
            else if (found.source == "CD-i" && !local.started)
                why = "could not start " + cdiEmu.exe.filename().u8string();
            else if (found.source == "SNES" && !local.started)
                why = "could not start " + snesEmu.exe.filename().u8string();
            else if ((found.source == "Game Boy" || found.source == "GBA") && !local.started)
                why = "could not start " + gbEmu.exe.filename().u8string();
            else if (found.source == "GameCube" && !local.started)
                why = "could not start " + gcEmu.exe.filename().u8string();
            else if (found.source == "Wii" && !local.started)
                why = "could not start " + wiiEmu.exe.filename().u8string();
            else if (found.source == "Wii U" && !local.started)
                why = "could not start " + wiiuEmu.exe.filename().u8string();
            else if (found.source == "Xbox" && !local.started)
                why = "could not start " + xboxEmu.exe.filename().u8string();
            else if (found.source == "Xbox 360" && !local.started)
                why = "could not start " + x360Launch.exe.filename().u8string();
            else if (found.source == "PS3" && !local.started)
                why = "could not start " + ps3Emu.exe.filename().u8string();
            else if (found.source == "PS4" && !local.started)
                why = "could not start " + ps4Core.exe.filename().u8string();
            else if (found.source == "PSP" && !local.started)
                why = "could not start " + pspEmu.exe.filename().u8string();
            else if (found.source == "PS Vita" && !local.started)
                why = "could not start " + vitaEmu.exe.filename().u8string();
            else if (found.source != "Steam" && !local.started)
                why = "could not start " + found.gamePath.filename().string();
            else if (local.viaLauncher)
                why = "launcher was open " + vlog::duration(local.launcherSeconds) +
                      " but the game never started; nothing recorded";
            else
                why = "no session detected -- the game never ran, or exited "
                      "immediately";
            vlog::item("Play", found.name, vlog::Status::Skipped, why);
        }

        if (played) {
            long long durationSeconds = 0;
            long long idleSeconds     = 0;
            for (const PlaySegment &seg : segments) {
                durationSeconds += static_cast<long long>(seg.end - seg.start);
                idleSeconds     += seg.idleSeconds;
            }

            // The duration is reported unaltered, with idle beside it rather
            // than taken out of it -- that is what goes in the log, and a
            // figure quietly missing its idle would not match what is on disk.
            std::string played_for = "played for " + vlog::duration(durationSeconds);
            if (idleSeconds > 0)
                played_for += " (" + vlog::duration(idleSeconds) + " idle)";
            if (segments.size() > 1)
                played_for += " across " + std::to_string(segments.size()) + " runs";
            if (local.viaLauncher)
                played_for += " | launcher open " +
                              vlog::duration(local.launcherSeconds) + ", not counted";
            vlog::item("Play", found.name, vlog::Status::Ok, played_for);

            // Each run was recorded, and queued for its sync, as it ended:
            // one session per run, so the history shows when the game was
            // actually up rather than one span bridging the launcher time.

            // Steam persists its own total when the game exits â€” drop our cached
            // copy so the refreshed list picks the new figure up.
            if (found.source == "Steam")
                refresh_steam_playtime();
        }

        // Refresh playtime display on main thread (lightweight â€” no re-scan).
        QMetaObject::invokeMethod(this, [this, played, playDir]() {
            m_playKeys.remove(playDir);
            refreshGameList();
            // No session was recorded, so nothing downstream can have changed.
            // Say so rather than implying a successful refresh.
            if (!played)
                setRecommendationStatus("No play session detected; recommendations unchanged");
        }, Qt::QueuedConnection);
    });

    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
}

void VortexBridge::setLaunchState(const QString &name, bool launching, bool running) {
    m_launchingGames.removeAll(name);
    m_playRunning.removeAll(name);
    if (launching) m_launchingGames.append(name);
    if (running)   m_playRunning.append(name);
    emit launchStateChanged();
}

// A launch is kept under the name it was started by, and a scan can retitle
// the row under it: the buttons need the title on screen now, or a running
// game reads PLAY and can be started, and counted, a second time.
QStringList VortexBridge::currentNames(const QStringList &launched) const {
    QStringList names;
    for (const QString &name : launched) {
        QString shown = name;
        const QString dir = m_launchDirs.value(name);
        for (const QVariant &entry : m_gameList) {
            const QVariantMap row = entry.toMap();
            if (!dir.isEmpty()
                && row.value("installDir").toString().compare(dir, Qt::CaseInsensitive) == 0) {
                shown = row.value("name").toString();
                break;
            }
        }
        names << shown;
    }
    return names;
}

// A PLAY started while a scan still held provisional keys, a game's first scan
// above all, was filed under a key the scan has now replaced. What it recorded
// so far moves to the resolved key, and its open runs record there from now on.
void VortexBridge::followPlayKeys() {
    for (auto it = m_playKeys.begin(); it != m_playKeys.end(); ++it) {
        const BridgeGame *game = nullptr;
        for (const BridgeGame &bg : m_internalGames)
            if (QString::fromStdString(bg.installDir.u8string()).toLower() == it.key())
                game = &bg;
        if (!game)
            continue;
        const std::string oldKey = it.value().toStdString();
        const std::string newKey = makePtKey(*game);
        if (newKey == oldKey)
            continue;
        // Another installed game still files under the old key: its hours
        // are not this one's to take.
        bool shared = false;
        for (const BridgeGame &bg : m_internalGames)
            shared = shared || (&bg != game && makePtKey(bg) == oldKey);
        if (shared) {
            vlog::line("Play", game->name + " is running under " + oldKey +
                                   ", which another game also uses -- left there");
            continue;
        }
        rekey_play_runs(oldKey, newKey, game->name);
        if (rekey_play_stats(oldKey, newKey, game->name))
            dropPlayedKey(QString::fromStdString(oldKey));
        m_keyMoves.insert(it.value(), QString::fromStdString(newKey));
        it.value() = QString::fromStdString(newKey);
        vlog::line("Play", game->name + " is running -- its time moves from " + oldKey +
                               " to " + newKey + " as the scan resolved it");
    }
}

// The same for a session that is over before the scan is: followPlayKeys() only
// knows games still running, so it was left under the provisional key and the
// game's card read "Never".
//
// Before the emulator imports (playedOnly false), because they top a game up to
// its emulator's own total, which already holds this session: moved after them,
// it would count twice. Then before the database sync and at delivery, for what
// closed in between. Returns the keys that were emptied.
//
// A session of an earlier scan, one Vortex was closed during, is moved too,
// but only onto a game with no time of its own yet: once it has some, there is
// no telling what that already includes.
QStringList VortexBridge::moveScanPlaytime(const std::vector<BridgeGame> &games,
                                           const std::vector<std::string> &scanKeys,
                                           bool playedOnly) {
    QSet<QString> played;
    {
        std::lock_guard<std::mutex> lock(m_scanPlayMutex);
        played = m_scanPlayKeys;
    }
    QStringList movedFrom;
    if (games.size() != scanKeys.size() || (playedOnly && played.isEmpty()))
        return movedFrom;

    // Two games can share a provisional key (one folder name in two places);
    // its time can only be moved when both turned out to be the same game.
    std::set<std::string> liveKeys;
    std::map<std::string, std::set<std::string>> targets;
    for (size_t i = 0; i < games.size(); ++i) {
        const std::string key = makePtKey(games[i]);
        liveKeys.insert(key);
        targets[scanKeys[i]].insert(key);
    }

    for (size_t i = 0; i < games.size(); ++i) {
        const BridgeGame &bg = games[i];
        const std::string &oldKey = scanKeys[i];
        const std::string newKey = makePtKey(bg);
        if (oldKey == newKey)
            continue;
        const bool now = played.contains(QString::fromStdString(oldKey));
        if (!now && (playedOnly || get_play_stat(oldKey).seconds <= 0
                     || get_play_stat(newKey).seconds > 0
                     || launcher_history_imported(newKey)))
            continue;
        if (liveKeys.count(oldKey) || targets[oldKey].size() > 1) {
            vlog::line("Scan", bg.name + ": playtime left on " + oldKey +
                                   " (shared with another game)");
            continue;
        }
        // The runs first: one closing between the two lands on the new key.
        rekey_play_runs(oldKey, newKey, bg.name);
        {
            std::lock_guard<std::mutex> lock(m_scanPlayMutex);
            m_scanMoves.insert(QString::fromStdString(oldKey), QString::fromStdString(newKey));
        }
        m_watch->rekey(bg.installDir, newKey, bg.name);
        if (rekey_play_stats(oldKey, newKey, bg.name)) {
            vlog::line("Scan", bg.name + ": played before the scan knew the game -- playtime "
                                         "moved " + oldKey + " -> " + newKey);
            movedFrom << QString::fromStdString(oldKey);
        }
    }
    return movedFrom;
}

void VortexBridge::finishScanPlays(const std::vector<std::string> &scanKeys) {
    moveScanPlaytime(m_internalGames, scanKeys, true);

    QHash<QString, QString> moves;
    bool played = false;
    {
        std::lock_guard<std::mutex> lock(m_scanPlayMutex);
        moves.swap(m_scanMoves);
        played = !m_scanPlayKeys.isEmpty();
        m_scanPlayKeys.clear();
    }
    // The refresh and sync a session asked for have waited for the scan under
    // the key it was played with.
    for (auto it = moves.cbegin(); it != moves.cend(); ++it) {
        dropPlayedKey(it.key());
        m_keyMoves.insert(it.key(), it.value());
        if (m_recordedKeys.remove(it.key()))
            m_recordedKeys.insert(it.value());
    }
    // Rows drawn while the scan ran read the provisional key.
    if (played || !moves.isEmpty())
        refreshGameList();
}

QStringList VortexBridge::runningGames() const {
    QStringList names = playRunningGames();
    for (const QString &name : m_watchRunning)
        if (!names.contains(name))
            names << name;
    return names;
}

// By folder rather than playtime key: early in a scan the rows still carry
// provisional keys, and a folder stays put through renames.
void VortexBridge::updateWatchRunning() {
    QStringList names;
    if (!m_watchDirs.isEmpty())
        for (const QVariant &entry : m_gameList) {
            const QVariantMap row = entry.toMap();
            const QString dir = row.value("installDir").toString();
            if (!dir.isEmpty() && m_watchDirs.contains(dir.toLower()))
                names << row.value("name").toString();
        }
    if (names == m_watchRunning)
        return;
    m_watchRunning = names;
    emit launchStateChanged();
}

void VortexBridge::quitGame(QString name) {
    if (!runningGames().contains(name))
        return;
    // The row's title can be a scan ahead of m_internalGames: match its folder too.
    const QString shownDir = findGameByName(m_gameList, name).value("installDir").toString();
    // Installed twice, the title is both copies': close the one that is running.
    QString runningDir;
    if (playRunningGames().contains(name))
        runningDir = m_launchDirs.value(name);
    for (const QVariant &entry : m_gameList) {
        if (!runningDir.isEmpty())
            break;
        const QVariantMap row = entry.toMap();
        const QString dir = row.value("installDir").toString();
        if (row.value("name").toString() == name && m_watchDirs.contains(dir.toLower()))
            runningDir = dir;
    }
    const int running = runningDir.isEmpty() ? -1 : uninstallIndex(name, runningDir);
    for (const BridgeGame &bg : m_internalGames) {
        if (running >= 0) {
            if (&bg != &m_internalGames[running])
                continue;
        } else if (QString::fromStdString(bg.name) != name
            && (shownDir.isEmpty()
                || QString::fromStdString(bg.installDir.string()).compare(shownDir, Qt::CaseInsensitive) != 0))
            continue;
        // A local game's installDir is its folder; fall back to the exe's own
        // in case a record ever arrives without one.
        if (bg.source == "Switch") {
            vlog::line("Play", "quitting " + bg.name + " -- closing its emulator");
            SwitchGameRef ref;
            ref.titleId = bg.switchTitleId;
            ref.names   = { bg.name, bg.scannedName,
                            switch_clean_name(bg.gamePath.stem().u8string()) };
            ref.rom     = bg.gamePath;
            QThread *thread = QThread::create([ref]() { quit_switch_game(ref); });
            connect(thread, &QThread::finished, thread, &QThread::deleteLater);
            thread->start();
            return;
        }
        if (bg.source == "3DS") {
            vlog::line("Play", "quitting " + bg.name + " -- closing Azahar");
            const N3dsGameRef ref = n3dsRefOf(bg);
            QThread *thread = QThread::create([ref]() { quit_n3ds_game(ref); });
            connect(thread, &QThread::finished, thread, &QThread::deleteLater);
            thread->start();
            return;
        }
        if (bg.source == "DS") {
            vlog::line("Play", "quitting " + bg.name + " -- closing its emulator");
            const DsGameRef ref = dsRefOf(bg);
            QThread *thread = QThread::create([ref]() { quit_ds_game(ref); });
            connect(thread, &QThread::finished, thread, &QThread::deleteLater);
            thread->start();
            return;
        }
        if (bg.source == "PS2") {
            vlog::line("Play", "quitting " + bg.name + " -- closing its emulator");
            const Ps2GameRef ref = ps2RefOf(bg);
            QThread *thread = QThread::create([ref]() { quit_ps2_game(ref); });
            connect(thread, &QThread::finished, thread, &QThread::deleteLater);
            thread->start();
            return;
        }
        if (bg.source == "PS1") {
            vlog::line("Play", "quitting " + bg.name + " -- closing its emulator");
            const Ps1GameRef ref = ps1RefOf(bg);
            QThread *thread = QThread::create([ref]() { quit_ps1_game(ref); });
            connect(thread, &QThread::finished, thread, &QThread::deleteLater);
            thread->start();
            return;
        }
        if (bg.source == "N64") {
            vlog::line("Play", "quitting " + bg.name + " -- closing its emulator");
            const N64GameRef ref = n64RefOf(bg);
            QThread *thread = QThread::create([ref]() { quit_n64_game(ref); });
            connect(thread, &QThread::finished, thread, &QThread::deleteLater);
            thread->start();
            return;
        }
        if (bg.source == "NES") {
            vlog::line("Play", "quitting " + bg.name + " -- closing its emulator");
            const NesGameRef ref = nesRefOf(bg);
            QThread *thread = QThread::create([ref]() { quit_nes_game(ref); });
            connect(thread, &QThread::finished, thread, &QThread::deleteLater);
            thread->start();
            return;
        }
        if (bg.source == "Atari 2600") {
            vlog::line("Play", "quitting " + bg.name + " -- closing its emulator");
            const A2600GameRef ref = a2600RefOf(bg);
            QThread *thread = QThread::create([ref]() { quit_a2600_game(ref); });
            connect(thread, &QThread::finished, thread, &QThread::deleteLater);
            thread->start();
            return;
        }
        if (bg.source == "Atari 5200") {
            vlog::line("Play", "quitting " + bg.name + " -- closing its emulator");
            const A5200GameRef ref = a5200RefOf(bg);
            QThread *thread = QThread::create([ref]() { quit_a5200_game(ref); });
            connect(thread, &QThread::finished, thread, &QThread::deleteLater);
            thread->start();
            return;
        }
        if (bg.source == "Atari 7800") {
            vlog::line("Play", "quitting " + bg.name + " -- closing its emulator");
            const A7800GameRef ref = a7800RefOf(bg);
            QThread *thread = QThread::create([ref]() { quit_a7800_game(ref); });
            connect(thread, &QThread::finished, thread, &QThread::deleteLater);
            thread->start();
            return;
        }
        if (bg.source == "Atari Jaguar") {
            vlog::line("Play", "quitting " + bg.name + " -- closing its emulator");
            const JaguarGameRef ref = jaguarRefOf(bg);
            QThread *thread = QThread::create([ref]() { quit_jaguar_game(ref); });
            connect(thread, &QThread::finished, thread, &QThread::deleteLater);
            thread->start();
            return;
        }
        if (is_sega_source(bg.source)) {
            vlog::line("Play", "quitting " + bg.name + " -- closing its emulator");
            const GenesisGameRef ref = genesisRefOf(bg);
            QThread *thread = QThread::create([ref]() { quit_genesis_game(ref); });
            connect(thread, &QThread::finished, thread, &QThread::deleteLater);
            thread->start();
            return;
        }
        if (bg.source == "Saturn") {
            vlog::line("Play", "quitting " + bg.name + " -- closing its emulator");
            const SaturnGameRef ref = saturnRefOf(bg);
            QThread *thread = QThread::create([ref]() { quit_saturn_game(ref); });
            connect(thread, &QThread::finished, thread, &QThread::deleteLater);
            thread->start();
            return;
        }
        if (bg.source == "Dreamcast") {
            vlog::line("Play", "quitting " + bg.name + " -- closing its emulator");
            const DreamcastGameRef ref = dreamcastRefOf(bg);
            QThread *thread = QThread::create([ref]() { quit_dreamcast_game(ref); });
            connect(thread, &QThread::finished, thread, &QThread::deleteLater);
            thread->start();
            return;
        }
        if (bg.source == "CD-i") {
            vlog::line("Play", "quitting " + bg.name + " -- closing its emulator");
            const CdiGameRef ref = cdiRefOf(bg);
            QThread *thread = QThread::create([ref]() { quit_cdi_game(ref); });
            connect(thread, &QThread::finished, thread, &QThread::deleteLater);
            thread->start();
            return;
        }
        if (bg.source == "SNES") {
            vlog::line("Play", "quitting " + bg.name + " -- closing its emulator");
            const SnesGameRef ref = snesRefOf(bg);
            QThread *thread = QThread::create([ref]() { quit_snes_game(ref); });
            connect(thread, &QThread::finished, thread, &QThread::deleteLater);
            thread->start();
            return;
        }
        if (bg.source == "Game Boy" || bg.source == "GBA") {
            vlog::line("Play", "quitting " + bg.name + " -- closing its emulator");
            const GbGameRef ref = gbRefOf(bg);
            QThread *thread = QThread::create([ref]() { quit_gb_game(ref); });
            connect(thread, &QThread::finished, thread, &QThread::deleteLater);
            thread->start();
            return;
        }
        if (bg.source == "GameCube") {
            vlog::line("Play", "quitting " + bg.name + " -- closing its emulator");
            const GcGameRef ref = gcRefOf(bg);
            QThread *thread = QThread::create([ref]() { quit_gc_game(ref); });
            connect(thread, &QThread::finished, thread, &QThread::deleteLater);
            thread->start();
            return;
        }
        if (bg.source == "Wii") {
            vlog::line("Play", "quitting " + bg.name + " -- closing Dolphin");
            const GcGameRef ref = wiiRefOf(bg);
            QThread *thread = QThread::create([ref]() { quit_wii_game(ref); });
            connect(thread, &QThread::finished, thread, &QThread::deleteLater);
            thread->start();
            return;
        }
        if (bg.source == "Wii U") {
            vlog::line("Play", "quitting " + bg.name + " -- closing Cemu");
            const WiiUGameRef ref = wiiuRefOf(bg);
            QThread *thread = QThread::create([ref]() { quit_wiiu_game(ref); });
            connect(thread, &QThread::finished, thread, &QThread::deleteLater);
            thread->start();
            return;
        }
        if (bg.source == "PS3") {
            vlog::line("Play", "quitting " + bg.name + " -- closing RPCS3");
            const Ps3GameRef ref = ps3RefOf(bg);
            QThread *thread = QThread::create([ref]() { quit_ps3_game(ref); });
            connect(thread, &QThread::finished, thread, &QThread::deleteLater);
            thread->start();
            return;
        }
        if (bg.source == "PS4") {
            vlog::line("Play", "quitting " + bg.name + " -- closing shadPS4");
            const Ps4GameRef ref = ps4RefOf(bg);
            QThread *thread = QThread::create([ref]() { quit_ps4_game(ref); });
            connect(thread, &QThread::finished, thread, &QThread::deleteLater);
            thread->start();
            return;
        }
        if (bg.source == "PS Vita") {
            vlog::line("Play", "quitting " + bg.name + " -- closing it in Vita3K");
            const VitaGameRef ref = vitaRefOf(bg);
            QThread *thread = QThread::create([ref]() { quit_vita_game(ref); });
            connect(thread, &QThread::finished, thread, &QThread::deleteLater);
            thread->start();
            return;
        }
        if (bg.source == "PSP") {
            vlog::line("Play", "quitting " + bg.name + " -- closing its emulator");
            const PspGameRef ref = pspRefOf(bg);
            QThread *thread = QThread::create([ref]() { quit_psp_game(ref); });
            connect(thread, &QThread::finished, thread, &QThread::deleteLater);
            thread->start();
            return;
        }
        if (bg.source == "Xbox 360") {
            vlog::line("Play", "quitting " + bg.name + " -- closing Xenia");
            const Xbox360GameRef ref = x360RefOf(bg);
            QThread *thread = QThread::create([ref]() { quit_xbox360_game(ref); });
            connect(thread, &QThread::finished, thread, &QThread::deleteLater);
            thread->start();
            return;
        }
        if (bg.source == "Xbox") {
            vlog::line("Play", "quitting " + bg.name + " -- closing xemu");
            const XboxGameRef ref = xboxRefOf(bg);
            QThread *thread = QThread::create([ref]() { quit_xbox_game(ref); });
            connect(thread, &QThread::finished, thread, &QThread::deleteLater);
            thread->start();
            return;
        }
        const fs::path dir = !bg.installDir.empty() ? bg.installDir
                                                    : bg.gamePath.parent_path();
        vlog::line("Play", "quitting " + bg.name);
        // Blocks through the grace period, so off the UI thread. The launch
        // thread or the watch notices the exit and flips the button back. A Riot
        // game is only asked to close, never killed: Vanguard refuses the
        // kill, and a match left that way is penalised.
        const bool allowForce = !bg.isRiot;
        QThread *thread = QThread::create([dir, allowForce]() {
            quit_games_in_dir(dir, 5, allowForce);
        });
        connect(thread, &QThread::finished, thread, &QThread::deleteLater);
        thread->start();
        return;
    }
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// uninstallGame â€” uses real installDir from m_internalGames.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
int VortexBridge::uninstallIndex(const QString &name, const QString &installDir) const {
    int byDir = -1, byName = -1, named = 0;
    for (int i = 0; i < static_cast<int>(m_internalGames.size()); ++i) {
        const BridgeGame &bg = m_internalGames[i];
        const bool sameName = QString::fromStdString(bg.name) == name;
        if (!installDir.isEmpty()
            && QString::compare(QString::fromStdString(bg.installDir.string()),
                                installDir, Qt::CaseInsensitive) == 0) {
            if (sameName)
                return i;
            if (byDir < 0)
                byDir = i;
        }
        if (sameName) {
            byName = i;
            ++named;
        }
    }
    // The title alone only when it is one game's: the same game can be
    // installed twice, or be there for two consoles.
    return byDir >= 0 ? byDir : named == 1 ? byName : -1;
}

QString VortexBridge::romUninstallProblem(const BridgeGame &bg) const {
    const QString name = QString::fromStdString(bg.name);
    if (launchingGames().contains(name) || runningGames().contains(name))
        return QStringLiteral("it is running -- quit it first");
    return {};
}

RomUninstallContext VortexBridge::romUninstallContext(const BridgeGame &bg) const {
    RomUninstallContext context = rom_uninstall_context(bg.source);
    for (const BridgeGame &other : m_internalGames)
        if (other.installDir != bg.installDir && !other.installDir.empty())
            context.otherGames.push_back(other.installDir);
    // Removed from the library, but still there.
    for (const QVariant &entry : m_removed) {
        const fs::path dir(entry.toMap().value("installDir").toString().toStdWString());
        if (!dir.empty() && dir != bg.installDir)
            context.otherGames.push_back(dir);
    }
    return context;
}

QString VortexBridge::uninstallQuestion(QString name, QString installDir) {
    const int index = uninstallIndex(name, installDir);
    if (index < 0) {
        emit uninstallBlocked(name, QStringLiteral("it could not be told which game is meant -- "
                                                   "uninstall it from the Library"), QString());
        return {};
    }
    const BridgeGame &bg = m_internalGames[index];
    if (!is_emulated_source(bg.source))
        return QStringLiteral("Delete the folder \"%1\" from disk?")
            .arg(QString::fromStdString(bg.installDir.filename().string()));

    QString problem = romUninstallProblem(bg);
    RomUninstallPlan plan;
    if (problem.isEmpty()) {
        plan = plan_rom_uninstall(bg.source, bg.installDir, romUninstallContext(bg));
        problem = QString::fromStdString(plan.error);
    }
    if (!problem.isEmpty()) {
        vlog::item("Uninstall", bg.name, vlog::Status::Skipped, problem.toStdString());
        emit uninstallBlocked(name, problem, QString::fromStdString(bg.source));
        return {};
    }
    return QStringLiteral("Delete %1 from disk? Saves are kept.")
        .arg(QString::fromStdString(rom_uninstall_summary(plan)));
}

// An emulated game's files, off the UI thread: a PS4 game is tens of thousands
// of them. Planned again there, so what is deleted is what is on disk now.
void VortexBridge::uninstallRom(const BridgeGame &bg) {
    const QString name = QString::fromStdString(bg.name);
    const QString problem = romUninstallProblem(bg);
    if (!problem.isEmpty()) {
        vlog::item("Uninstall", bg.name, vlog::Status::Skipped, problem.toStdString());
        emit uninstallBlocked(name, problem, QString::fromStdString(bg.source));
        return;
    }
    const QString key = QString::fromStdString(bg.installDir.string()).toLower();
    if (m_pendingRomUninstalls.contains(key))
        return;
    m_pendingRomUninstalls.insert(key);

    const RomUninstallContext context = romUninstallContext(bg);
    QThread *thread = QThread::create([this, name, key, context, title = bg.name,
                                       source = bg.source, game = bg.installDir]() {
        const RomUninstallPlan plan = plan_rom_uninstall(source, game, context);
        for (const fs::path &file : plan.files)
            vlog::line("Uninstall", title + " (" + source + "): deleting " + file.u8string());
        for (const fs::path &folder : plan.folders)
            vlog::line("Uninstall", title + " (" + source + "): deleting folder " + folder.u8string());
        const std::string failure = run_rom_uninstall(plan);
        std::error_code ec;
        const bool gone = !fs::exists(game, ec);
        vlog::item("Uninstall", title, failure.empty() ? vlog::Status::Ok : vlog::Status::Fail,
                   failure.empty() ? "deleted; saves kept" : failure);
        QMetaObject::invokeMethod(this, [this, name, key, failure, gone, source]() {
            m_pendingRomUninstalls.remove(key);
            m_facts->forgetInstallSize(key);
            if (!failure.empty())
                emit uninstallBlocked(name, QString::fromStdString(failure),
                                      QString::fromStdString(source));
            // Re-scan so the removed game disappears from the grid.
            if (gone)
                loadGames();
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
}

void VortexBridge::uninstallGame(QString name, QString installDir) {
    const int index = uninstallIndex(name, installDir);
    if (index < 0) {
        vlog::item("Uninstall", name.toStdString(), vlog::Status::Skipped,
                   "no one game matches that name and folder");
        emit uninstallBlocked(name, QStringLiteral("it could not be told which game is meant -- "
                                                   "uninstall it from the Library"), QString());
        return;
    }
    // A copy: a rescan started below replaces the list it is in.
    const BridgeGame bg = m_internalGames[index];
    if (is_emulated_source(bg.source)) {
        uninstallRom(bg);
        return;
    }
    if (bg.source == "Epic") {
        uninstallEpicGame(bg);
        return;
    }
    // The Riot Client removes its own games, after its own prompt.
    // Deleting the folder under it would leave Riot -- and so this
    // scan -- still listing the game.
    RiotGame riot;
    if (bg.source != "Steam" && read_riot_install(bg.installDir, riot)) {
        if (uninstall_riot_game(riot))
            watchRiotUninstall(riot.installDir);
        return;
    }
    const int steamAppId = bg.source == "Steam"
                               ? bg.appid
                               : get_steam_appid_for_install_dir(bg.installDir);
    if (steamAppId > 0) {
        // Steam does the removal itself, after its own prompt, so a
        // re-scan now would still find the game. Wait for it instead.
        if (uninstall_steam_game_by_appid(steamAppId))
            watchSteamUninstall(steamAppId);
        return;
    }
    std::error_code ec;
    fs::remove_all(bg.installDir, ec);
    // Re-scan so the removed game disappears from the grid.
    loadGames();
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// watchRiotUninstall â€” re-scan once the Riot Client has removed the game.
//
// The same shape as watchSteamUninstall below: the client's uninstall returns
// before the player has confirmed anything, so the folder is polled until it
// goes, and the poll gives up after a while in case they cancelled.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
void VortexBridge::watchRiotUninstall(const fs::path &installDir,
                                      const std::string &store) {
    const QString key = QString::fromStdString(installDir.string()).toLower();
    if (m_pendingRiotUninstalls.contains(key))
        return;
    m_pendingRiotUninstalls.insert(key);

    constexpr int kPollMs   = 2000;
    constexpr int kGiveUpMs = 30 * 60 * 1000;

    auto *timer = new QTimer(this);
    timer->setInterval(kPollMs);
    auto elapsed = std::make_shared<QElapsedTimer>();
    elapsed->start();
    connect(timer, &QTimer::timeout, this, [this, timer, elapsed, installDir, key, store]() {
        std::error_code ec;
        const bool gone = !fs::exists(installDir, ec);
        if (!gone && elapsed->elapsed() < kGiveUpMs)
            return;
        timer->stop();
        timer->deleteLater();
        m_pendingRiotUninstalls.remove(key);
        if (gone) {
            vlog::line("Library", store + " removed " + installDir.string()
                                      + " -- rescanning");
            loadGames();
        }
    });
    timer->start();
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// watchSteamUninstall â€” re-scan once Steam has actually removed the game.
//
// steam://uninstall returns as soon as Steam's confirm dialog is up; the
// manifest only goes after the player confirms there. Polled rather than
// watched with QFileSystemWatcher because the game can sit in any of Steam's
// libraries. The poll gives up after a while so a dialog the player cancelled
// does not keep a timer alive for the rest of the session.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
void VortexBridge::watchSteamUninstall(int appid) {
    if (m_pendingSteamUninstalls.contains(appid))
        return;
    m_pendingSteamUninstalls.insert(appid);

    constexpr int kPollMs   = 2000;
    constexpr int kGiveUpMs = 30 * 60 * 1000;

    auto *timer = new QTimer(this);
    timer->setInterval(kPollMs);
    auto elapsed = std::make_shared<QElapsedTimer>();
    elapsed->start();
    connect(timer, &QTimer::timeout, this, [this, timer, elapsed, appid]() {
        const bool gone = !is_steam_app_installed(appid);
        if (!gone && elapsed->elapsed() < kGiveUpMs)
            return;
        timer->stop();
        timer->deleteLater();
        m_pendingSteamUninstalls.remove(appid);
        if (gone) {
            vlog::line("Library", "Steam removed app " + std::to_string(appid)
                                      + " -- rescanning");
            loadGames();
        }
    });
    timer->start();
}

bool VortexBridge::reduceMotion() const
{
#ifdef _WIN32
    BOOL animations = TRUE;
    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0))
        return !animations;
#endif
    return false;
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// Steam installs: the launcher's drive picker, and the sweep on the card.
//
// installSteamGameTo() hands the chosen library to the running Steam client
// (steam_client_internal.h), so no Steam window opens. installSteamGame() is
// the old route through Steam's own dialog, kept as the fallback. Either way
// the install is then followed once a second until Steam reports it fully
// installed, and only then rescanned -- a first install's manifest exists from
// the moment it is queued, and read_installed_steam_games() leaves it out of
// the library until it is done.
//
// Every step goes to vortex.log under [SteamInstall]: the route and why,
// Steam's answer, first bytes, every 10%, and how it ended.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
QString VortexBridge::ownedSteamName(int appid) const {
    for (const QVariant &entry : m_ownedSteamAll) {
        const QVariantMap owned = entry.toMap();
        if (owned.value("appid").toInt() == appid)
            return owned.value("name").toString();
    }
    return QStringLiteral("appid %1").arg(appid);
}

void VortexBridge::installSteamGame(int appid) {
    if (appid <= 0)
        return;
    if (m_cancellingInstalls.contains(appid)) {
        vlog::item("SteamInstall", "install appid " + std::to_string(appid), vlog::Status::Skipped,
                   "a cancel is still clearing its files");
        return;
    }
    vlog::line("SteamInstall", "Install " + ownedSteamName(appid).toStdString() + " (appid " +
                                   std::to_string(appid) + ") -- route: dialog (steam://install)");
    if (install_steam_game_by_appid(appid))
        trackSteamInstall(appid, QStringLiteral("dialog"));
    else
        vlog::item("SteamInstall", "steam://install", vlog::Status::Fail, "could not open Steam");
}

void VortexBridge::requestSteamLibraries() {
    QThread *thread = QThread::create([this]() {
        const bool clientRoute = steam_internal_available();
        QVariantList rows;
        for (const SteamLibrary &lib : steam_libraries()) {
            QVariantMap row;
            row["folderIndex"] = lib.folderIndex;
            row["path"]        = QString::fromStdString(lib.root.string());
            row["drive"]       = QString::fromStdString(lib.drive);
            row["label"]       = QString::fromStdString(lib.label);
            row["freeBytes"]   = static_cast<qulonglong>(lib.freeBytes);
            row["totalBytes"]  = static_cast<qulonglong>(lib.totalBytes);
            row["isDefault"]   = lib.isDefault;
            rows << row;
        }
        QMetaObject::invokeMethod(this, [this, rows, clientRoute]() {
            emit steamLibrariesReady(rows, clientRoute);
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
}

void VortexBridge::installSteamGameTo(int appid, int folderIndex) {
    if (appid <= 0 || m_installWatches.contains(appid))
        return;
    if (m_cancellingInstalls.contains(appid)) {
        vlog::item("SteamInstall", "install appid " + std::to_string(appid), vlog::Status::Skipped,
                   "a cancel is still clearing its files");
        return;
    }
    const QString name = ownedSteamName(appid);
    vlog::line("SteamInstall", "Install " + name.toStdString() + " (appid " + std::to_string(appid) +
                                   ") into library folder " + std::to_string(folderIndex));

    // Shown at once, before Steam has answered, so the click has a visible
    // effect even when the client takes a moment.
    trackSteamInstall(appid, QStringLiteral("client"));

    QThread *thread = QThread::create([this, appid, folderIndex, name]() {
        const SteamInstallRequest req = install_steam_game_to(appid, folderIndex);
        QMetaObject::invokeMethod(this, [this, appid, req, name]() {
            vlog::item("SteamInstall", name.toStdString(),
                       req.started ? vlog::Status::Ok : vlog::Status::Fail, req.detail);
            auto it = m_installWatches.find(appid);
            if (it == m_installWatches.end())
                return;
            if (!req.started) {
                finishSteamInstall(appid, QStringLiteral("could not be started"), false);
                emit steamInstallFailed(appid, QStringLiteral("Steam could not start the install."));
                return;
            }
            if (!req.viaClient)
                it->route = QStringLiteral("dialog");
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
}

// One click, no confirm. The card drops its overlay at once and the cancel
// carries on in the background: Steam's UninstallApp, then the sweep of what
// it leaves (see cancel_steam_install()). A re-install of the same game waits
// for that to finish, so it cannot race the deletion.
void VortexBridge::cancelSteamInstall(int appid) {
    if (appid <= 0 || m_cancellingInstalls.contains(appid))
        return;
    const QString name = m_installWatches.contains(appid) ? m_installWatches.value(appid).name
                                                          : ownedSteamName(appid);
    vlog::line("SteamInstall", "Cancel requested for " + name.toStdString() + " (appid " +
                                   std::to_string(appid) + ")");
    m_cancellingInstalls.insert(appid);
    finishSteamInstall(appid, QStringLiteral("cancelled by player"), false);

    QThread *thread = QThread::create([this, appid, name]() {
        const SteamCancelResult res = cancel_steam_install(appid);
        QMetaObject::invokeMethod(this, [this, appid, name, res]() {
            m_cancellingInstalls.remove(appid);
            if (res.cancelled) {
                vlog::item("SteamInstall", name.toStdString(), vlog::Status::Ok,
                           "download cancelled, removed " + std::to_string(res.filesRemoved) +
                               " files (" + std::to_string(res.bytesRemoved / (1024 * 1024)) + " MB)");
                return;
            }
            vlog::item("SteamInstall", name.toStdString(), vlog::Status::Fail,
                       "cancel did not complete: " + res.detail);
            emit steamInstallFailed(appid, QStringLiteral("Steam could not cancel the download."));
            // Still downloading after all: put the overlay back.
            if (!res.detail.empty() && res.detail.rfind("refused", 0) != 0
                && res.detail.find("nothing downloading") == std::string::npos)
                trackSteamInstall(appid, QStringLiteral("steam"));
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
}

void VortexBridge::pauseSteamInstall(int appid)  { setSteamInstallPaused(appid, true); }
void VortexBridge::resumeSteamInstall(int appid) { setSteamInstallPaused(appid, false); }

void VortexBridge::setSteamInstallState(int appid, const QString &state) {
    const QString key = QString::number(appid);
    if (!m_steamInstalls.contains(key))
        return;
    QVariantMap entry = m_steamInstalls.value(key).toMap();
    entry["state"] = state;
    m_steamInstalls.insert(key, entry);
    emit steamInstallsChanged();
}

// The button flips at once and Steam is told in the background; the poll is
// held off for a few seconds (applySteamInstallStatus) so it does not flip the
// button back before Steam has acted. A refusal puts it back as it was.
void VortexBridge::setSteamInstallPaused(int appid, bool paused) {
    auto it = m_installWatches.find(appid);
    if (it == m_installWatches.end() || m_cancellingInstalls.contains(appid))
        return;
    const QString before = m_steamInstalls.value(QString::number(appid)).toMap()
                               .value("state").toString();
    if ((before == QLatin1String("paused")) == paused || before == QLatin1String("done"))
        return;
    vlog::line("SteamInstall", std::string(paused ? "Pause" : "Resume") + " requested for " +
                                   it->name.toStdString() + " (appid " + std::to_string(appid) + ")");

    it->pendingPaused = paused;
    it->pendingSince.start();
    setSteamInstallState(appid, paused ? QStringLiteral("paused")
                                : it->percent > 0 ? QStringLiteral("downloading")
                                                  : QStringLiteral("starting"));

    QThread *thread = QThread::create([this, appid, paused, before]() {
        const bool ok = set_steam_install_paused(appid, paused);
        QMetaObject::invokeMethod(this, [this, appid, paused, before, ok]() {
            if (ok)
                return;
            auto w = m_installWatches.find(appid);
            if (w == m_installWatches.end())
                return;
            w->pendingSince.invalidate();
            setSteamInstallState(appid, before);
            emit steamInstallFailed(appid, paused ? QStringLiteral("Steam could not pause the download.")
                                                  : QStringLiteral("Steam could not resume the download."));
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
}

void VortexBridge::trackSteamInstall(int appid, const QString &route) {
    if (m_installWatches.contains(appid))
        return;
    InstallWatch watch;
    watch.name = ownedSteamName(appid);
    watch.route = route;
    watch.clock.start();
    m_installWatches.insert(appid, watch);

    QVariantMap entry;
    entry["state"] = QStringLiteral("starting");
    entry["percent"] = 0;
    m_steamInstalls.insert(QString::number(appid), entry);
    emit steamInstallsChanged();

    if (!m_installPoll) {
        m_installPoll = new QTimer(this);
        m_installPoll->setInterval(1000);
        connect(m_installPoll, &QTimer::timeout, this, &VortexBridge::pollSteamInstalls);
    }
    if (!m_installPoll->isActive())
        m_installPoll->start();
}

void VortexBridge::pollSteamInstalls() {
    if (m_installWatches.isEmpty()) {
        m_installPoll->stop();
        return;
    }
    // One round at a time: a slow answer from Steam must not pile up threads.
    if (m_installPollBusy)
        return;
    m_installPollBusy = true;

    const QList<int> appids = m_installWatches.keys();
    QThread *thread = QThread::create([this, appids]() {
        for (int appid : appids) {
            const SteamInstallStatus st = steam_install_progress(appid);
            const QString source = QString::fromStdString(st.source);
            QMetaObject::invokeMethod(this, [this, appid, st, source]() {
                applySteamInstallStatus(appid, static_cast<int>(st.phase), st.done, st.total,
                                        st.downloaded, st.secondsLeft, source);
            }, Qt::QueuedConnection);
        }
        QMetaObject::invokeMethod(this, [this]() { m_installPollBusy = false; },
                                  Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
}

void VortexBridge::applySteamInstallStatus(int appid, int phaseValue, qulonglong done,
                                           qulonglong total, qulonglong downloaded,
                                           uint secondsLeft, const QString &source) {
    auto it = m_installWatches.find(appid);
    if (it == m_installWatches.end())
        return;
    InstallWatch &w = *it;
    using Phase = SteamInstallStatus::Phase;
    const auto phase = static_cast<Phase>(phaseValue);
    const std::string tag = w.name.toStdString() + " (appid " + std::to_string(appid) + ")";
    const qint64 elapsedMs = w.clock.elapsed();

    if (phase == Phase::Installed) {
        if (!w.seenActive && w.route == QLatin1String("client") && elapsedMs < 3000)
            return;   // Steam has not registered the request yet
        finishSteamInstall(appid, QStringLiteral("completed"), true);
        return;
    }
    if (phase == Phase::NotInstalled || phase == Phase::Unknown) {
        // Before Steam has picked the request up, "not installed" is simply
        // what it was a moment ago -- or, on the dialog route, a player who
        // has not clicked Install yet. After, it means the download was
        // cancelled or removed in Steam.
        if (w.seenActive) {
            finishSteamInstall(appid, QStringLiteral("cancelled or removed in Steam"), false);
        } else if (elapsedMs > 30LL * 60 * 1000) {
            finishSteamInstall(appid, QStringLiteral("gave up: Steam never started it (30 min)"), false);
        }
        return;
    }

    w.seenActive = true;
    int percent = total > 0 ? static_cast<int>(done * 100 / total) : 0;
    percent = std::clamp(percent, 0, 99);   // 100 only once Steam says installed
    w.percent = std::max(w.percent, percent);

    // Network rate: the download counter's change over the last ~5 s of
    // polls. Steam's own rate is of disk writes, which runs ahead of the
    // network by however much the game compresses.
    uint bytesPerSecond = 0;
    if (downloaded > 0) {
        auto &samples = w.downloadSamples;
        if (!samples.isEmpty() && downloaded < samples.last().second)
            samples.clear();   // counter restarted
        samples.append({elapsedMs, downloaded});
        while (samples.size() > 2 && elapsedMs - samples.first().first > 5000)
            samples.removeFirst();
        const qint64 spanMs = elapsedMs - samples.first().first;
        if (spanMs >= 900)
            bytesPerSecond = static_cast<uint>((downloaded - samples.first().second) * 1000 / spanMs);
    } else {
        w.downloadSamples.clear();
    }

    // Steam takes a moment to act on a pause or resume. Until it does, a poll
    // still showing the old phase must not flip the button back.
    if (w.pendingSince.isValid()) {
        if (w.pendingSince.elapsed() < 3000 && (phase == Phase::Paused) != w.pendingPaused)
            return;
        w.pendingSince.invalidate();
    }

    QString state;
    if (phase == Phase::Paused)
        state = QStringLiteral("paused");
    else if (phase == Phase::Downloading && done > 0)
        state = QStringLiteral("downloading");
    else
        state = QStringLiteral("starting");

    if (state != w.phase) {
        vlog::line("SteamInstall", tag + ": " + state.toStdString() + " (source " +
                                       source.toStdString() + ")");
        w.phase = state;
    }
    if (done > 0 && !w.bytesLogged) {
        w.bytesLogged = true;
        vlog::line("SteamInstall", tag + ": first bytes after " +
                                       vlog::duration(elapsedMs / 1000) + ", total " +
                                       std::to_string(total / (1024 * 1024)) + " MB");
    }
    if (w.percent / 10 != w.lastDecile && done > 0) {
        w.lastDecile = w.percent / 10;
        vlog::line("SteamInstall", tag + ": " + std::to_string(w.percent) + "% -- " +
                                       std::to_string(done / (1024 * 1024)) + "/" +
                                       std::to_string(total / (1024 * 1024)) + " MB, " +
                                       std::to_string(bytesPerSecond / (1024 * 1024)) + " MB/s (" +
                                       source.toStdString() + ")");
    }

    QVariantMap entry;
    entry["state"]          = state;
    entry["percent"]        = w.percent;
    entry["done"]           = done;
    entry["total"]          = total;
    entry["bytesPerSecond"] = bytesPerSecond;
    entry["secondsLeft"]    = secondsLeft;
    m_steamInstalls.insert(QString::number(appid), entry);
    emit steamInstallsChanged();
}

void VortexBridge::finishSteamInstall(int appid, const QString &outcome, bool rescan) {
    auto it = m_installWatches.find(appid);
    if (it == m_installWatches.end())
        return;
    const InstallWatch w = *it;
    m_installWatches.erase(it);
    vlog::item("SteamInstall", w.name.toStdString() + " (appid " + std::to_string(appid) + ")",
               rescan ? vlog::Status::Ok
                      : m_cancellingInstalls.contains(appid) ? vlog::Status::Skipped
                                                             : vlog::Status::Fail,
               outcome.toStdString() + " after " + vlog::duration(w.clock.elapsed() / 1000) +
                   ", route " + w.route.toStdString());

    if (!rescan) {
        m_steamInstalls.remove(QString::number(appid));
        emit steamInstallsChanged();
        return;
    }

    // A moment at 100% before the card turns into an installed one.
    QVariantMap entry;
    entry["state"] = QStringLiteral("done");
    entry["percent"] = 100;
    m_steamInstalls.insert(QString::number(appid), entry);
    emit steamInstallsChanged();
    vlog::line("SteamInstall", "Rescanning the library for " + w.name.toStdString());
    loadGames();
    QTimer::singleShot(2500, this, [this, appid]() {
        if (m_installWatches.contains(appid))
            return;   // installing again already
        m_steamInstalls.remove(QString::number(appid));
        emit steamInstallsChanged();
    });
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// Owned Steam games that are not installed â€” the Library's NOT INSTALLED toggle.
//
// The list comes from Player.GetOwnedGames (and the family's from
// FamilyGroups), which SteamLogin.qml asks through the store's own API proxy
// from inside a page of the Steam store session the user signed in to there.
// That session lives in its own WebEngine profile and no token crosses into
// C++: only the answers do (setSteamPageResult()), and what is cached is
// them -- appids, names and playtime.
//
// Sessions and caches are kept per Steam account, and the one shown is the
// account the Steam client is on (steam_current_steamid(), polled), so
// switching accounts in Steam switches the list and switching back needs no
// new sign-in.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
namespace {
QString steamKey(unsigned long long id) { return QString::number(id); }
}

// Id 0 names the single files from before caches were kept per account.
fs::path VortexBridge::ownedSteamCachePath(unsigned long long id) const {
    return m_baseDir / (id == 0 ? std::string("steam_owned_cache.json")
                                : "steam_owned_cache_" + std::to_string(id) + ".json");
}

fs::path VortexBridge::familySteamCachePath(unsigned long long id) const {
    return m_baseDir / (id == 0 ? std::string("steam_family_cache.json")
                                : "steam_family_cache_" + std::to_string(id) + ".json");
}

void VortexBridge::loadOwnedSteamCache() {
    loadOwnedArtCache();
    loadSteamCachesFor(m_steamActiveId);
}

// Only an account with a session here has a list worth showing.
void VortexBridge::loadSteamCachesFor(unsigned long long id) {
    m_ownedSteamAll.clear();
    m_familySteamAll.clear();
    m_familyMembers.clear();
    if (id == 0 || !m_steamSessions.contains(steamKey(id)))
        return;

    QFile file(pathToQString(ownedSteamCachePath(id)));
    if (file.open(QIODevice::ReadOnly)) {
        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
        if (doc.isArray())
            m_ownedSteamAll = doc.array().toVariantList();
    }
    QFile family(pathToQString(familySteamCachePath(id)));
    if (family.open(QIODevice::ReadOnly)) {
        const QJsonObject cached = QJsonDocument::fromJson(family.readAll()).object();
        m_familySteamAll = cached.value("apps").toArray().toVariantList();
        m_familyMembers  = cached.value("members").toObject().toVariantMap();
    }
}

void VortexBridge::saveFamilySteamCache(unsigned long long id, const QVariantList &apps,
                                        const QVariantMap &members) const {
    if (id == 0)
        return;
    QFile file(pathToQString(familySteamCachePath(id)));
    if (apps.isEmpty() && members.isEmpty()) {
        file.remove();
        return;
    }
    QJsonObject cached;
    cached["apps"]    = QJsonArray::fromVariantList(apps);
    cached["members"] = QJsonObject::fromVariantMap(members);
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        file.write(QJsonDocument(cached).toJson(QJsonDocument::Compact));
}

void VortexBridge::saveOwnedSteamCache(unsigned long long id, const QVariantList &list) const {
    if (id == 0)
        return;
    QFile file(pathToQString(ownedSteamCachePath(id)));
    if (list.isEmpty()) {
        file.remove();
        return;
    }
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        file.write(QJsonDocument(QJsonArray::fromVariantList(list))
                       .toJson(QJsonDocument::Compact));
}

QJsonObject VortexBridge::activeSteamSession() const {
    if (m_steamActiveId == 0)
        return {};
    return m_steamSessions.value(steamKey(m_steamActiveId)).toObject();
}

bool VortexBridge::steamSignedIn() const {
    return activeSteamSession().value("state").toString() == QLatin1String("ok");
}

QString VortexBridge::steamLoginProfileName() const {
    const QString mapped = activeSteamSession().value("profile").toString();
    if (!mapped.isEmpty())
        return mapped;
    return QStringLiteral("VortexSteam-")
         + (m_steamActiveId ? steamKey(m_steamActiveId) : QStringLiteral("new"));
}

// Every ten seconds and after each scan. A switch counts once two reads in a
// row agree, so the moment Steam spends between accounts is not one.
void VortexBridge::pollSteamAccount() {
    const unsigned long long id = steam_current_steamid();
    if (id == m_steamActiveId) {
        m_steamActiveCandidate = id;
        return;
    }
    if (id != m_steamActiveCandidate) {
        m_steamActiveCandidate = id;
        return;
    }
    applySteamAccount(id);
}

void VortexBridge::applySteamAccount(unsigned long long id) {
    m_steamActiveId = id;
    m_steamActiveCandidate = id;
    m_steamWrongAccount = false;
    m_ownedFetchError.clear();
    m_ownedFetchClock.invalidate();
    m_steamAskClock.invalidate();
    m_steamLegacyAsked = false;
    loadSteamCachesFor(id);

    const QJsonObject session = activeSteamSession();
    vlog::line("Steam", std::string("Steam client switched accounts -- ") +
                        (session.isEmpty() ? "no session here for it yet"
                         : session.value("state").toString() == QLatin1String("ok")
                             ? "signed in here" : "its session here had ended, checking it"));
    rebuildOwnedSteamGames();
    emit familyChanged();
    emit steamAccountChanged();
    requestOwnedSteamRefresh(true, QStringLiteral("Steam account switched"));
}

QString VortexBridge::steamOwnedStatus() const {
    if (m_steamWrongAccount)
        return QStringLiteral("That was a different Steam account from the one Steam is on. "
                              "Sign in with the account Steam is using.");
    const QJsonObject session = activeSteamSession();
    if (session.isEmpty()) {
        // The sign-in from before per-account sessions is still being matched
        // to its account; nothing to say until it is.
        if (!m_steamLegacyProfile.isEmpty())
            return {};
        return m_steamSessions.isEmpty()
            ? QStringLiteral("Sign in to Steam to see the games you own but haven't installed.")
            : QStringLiteral("Steam is on an account Vortex isn't signed in to yet. "
                             "Sign in to see its games.");
    }
    if (session.value("state").toString() != QLatin1String("ok"))
        return QStringLiteral("Your Steam session has ended. Sign in again to refresh this list.");
    if (!m_ownedFetchError.isEmpty())
        return QStringLiteral("Couldn't refresh your Steam library (%1).").arg(m_ownedFetchError);
    return {};
}

// Narrows the cached owned list to what is not installed, as library-shaped
// rows. Runs again after every scan, so a game installed since drops out.
void VortexBridge::rebuildOwnedSteamGames() {
    QSet<int> installed;
    for (const BridgeGame &bg : m_internalGames) {
        if (bg.source == "Steam" && bg.appid > 0)
            installed.insert(bg.appid);
    }

    // The account's own games, then what its Steam Family lends it. A game it
    // owns as well comes from its own licence, so the family copy is dropped.
    QVariantList candidates = m_ownedSteamAll;
    QSet<int> ownAppids;
    for (const QVariant &entry : m_ownedSteamAll)
        ownAppids.insert(entry.toMap().value("appid").toInt());
    for (const QVariant &entry : m_familySteamAll) {
        QVariantMap shared = entry.toMap();
        if (ownAppids.contains(shared.value("appid").toInt()))
            continue;
        const QVariantList owners = shared.value("ownerIds").toList();
        shared["sharedById"] = owners.isEmpty() ? QString() : owners.first().toString();
        candidates << shared;
    }

    // Before the rows are built, which carry the dates.
    const auto keysOf = [](const QVariantList &games) {
        QStringList keys;
        for (const QVariant &entry : games) {
            const int appid = entry.toMap().value("appid").toInt();
            if (appid > 0)
                keys << LibraryFacts::steamKey(appid);
        }
        return keys;
    };
    const QString account = QString::number(m_steamActiveId);
    m_facts->recordOwned("steam:" + account, keysOf(m_ownedSteamAll));
    m_facts->recordOwned("family:" + account, keysOf(m_familySteamAll));

    const fs::path imageRoot = m_baseDir / "Images";
    QVariantList rows;
    for (const QVariant &entry : candidates) {
        const QVariantMap owned = entry.toMap();
        const int appid = owned.value("appid").toInt();
        const QString name = owned.value("name").toString();
        // A game taken out of the launcher stays out, installed or not.
        if (appid <= 0 || name.isEmpty() || installed.contains(appid) || isRemovedName(name))
            continue;

        // Art left behind by an earlier install first; Steam's CDN otherwise,
        // which carries library art for most apps on the store. Not all: old
        // and delisted ones 404 on library_600x900.jpg, and the cover that
        // replaced it last time (ownedSteamCoverFailed()) stands in for it.
        const fs::path gameDir = imageRoot / steamgriddb_image_folder_name(name.toStdString());
        std::error_code ec;
        const bool hasLocalArt = fs::exists(gameDir, ec);
        const auto art = [&](const char *type, const char *file) {
            const QString local = hasLocalArt ? findImagePath(gameDir, type) : QString();
            return local.isEmpty() ? steamArtUrl(appid, QString::fromLatin1(file)) : local;
        };
        QString cover = hasLocalArt ? findImagePath(gameDir, "grid") : QString();
        if (cover.isEmpty()) {
            cover = m_ownedArtCache.value(appid).value("cover").toString();
            // A header.jpg stand-in a week old: SteamGridDB may have a grid now.
            if (!cover.isEmpty() && !ownedArtCacheIsFresh(appid)
                && !m_ownedArtAsked.contains(appid)) {
                m_ownedArtAsked.insert(appid);
                m_ownedArtQueue.append(appid);
            }
            if (cover.isEmpty())
                cover = steamArtUrl(appid, QStringLiteral("library_600x900.jpg"));
        }

        const qlonglong seconds = owned.value("playtimeMinutes").toLongLong() * 60;

        QVariantMap row;
        row["name"]         = name;
        row["source"]       = QStringLiteral("Steam");
        row["appid"]        = appid;
        row["steamAppId"]   = appid;
        row["installDir"]   = QString();
        row["gamePath"]     = QString();
        row["installed"]    = false;
        // Nothing to launch or uninstall: launchGameFrom() and uninstallGame()
        // only look in m_internalGames. The details page reads this.
        row["matched"]      = false;
        row["notInstalled"] = true;
        row["familyShared"] = owned.contains("sharedById");
        row["sharedById"]   = owned.value("sharedById").toString();
        row["coverPath"]    = cover;
        row["heroPath"]     = art("hero", "library_hero.jpg");
        row["logoPath"]     = art("logo", "logo.png");
        row["playtime"]        = formatPlaytimeLabel(seconds);
        row["playtimeSeconds"] = seconds;
        row["lastPlayedAt"]    = owned.value("lastPlayed").toLongLong();
        row["status"]       = get_game_preference(name.toStdString());
        describeOwnedRow(row);
        rows << row;
    }

    m_ownedSteamGames = rows;
    emit ownedSteamGamesChanged();
    queueMetadataFill();
    pumpOwnedArtLookups();
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// Covers for owned games Steam's CDN has no library_600x900.jpg for.
//
// Driven by the card itself: QML reports a cover that failed to load, and the
// game moves one step down the chain. Asking up front would be a HEAD per owned
// game on every rebuild -- hundreds, for the handful that need it.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
fs::path VortexBridge::ownedArtCachePath() const {
    return m_baseDir / "owned_steam_art.json";
}

void VortexBridge::loadOwnedArtCache() {
    m_ownedArtCache.clear();
    QFile file(pathToQString(ownedArtCachePath()));
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    for (auto it = root.constBegin(); it != root.constEnd(); ++it) {
        const int appId = it.key().toInt();
        if (appId > 0 && it.value().isObject())
            m_ownedArtCache.insert(appId, it.value().toObject().toVariantMap());
    }
}

void VortexBridge::saveOwnedArtCache() const {
    QJsonObject root;
    for (auto it = m_ownedArtCache.constBegin(); it != m_ownedArtCache.constEnd(); ++it)
        root.insert(QString::number(it.key()), QJsonObject::fromVariantMap(it.value()));
    QFile file(pathToQString(ownedArtCachePath()));
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
}

// SteamGridDB's grid is final. Steam's header.jpg is what was left when
// SteamGridDB had nothing, and is asked about again once it ages out, on the
// same clock as live art.
bool VortexBridge::ownedArtCacheIsFresh(int appId) const {
    const auto it = m_ownedArtCache.constFind(appId);
    if (it == m_ownedArtCache.constEnd())
        return false;
    if (it.value().value("fromSgdb").toBool())
        return true;
    const qint64 at = it.value().value("at").toLongLong();
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    return at > 0 && now >= at && now - at < kLiveArtEmptyRetrySeconds;
}

QString VortexBridge::ownedSteamCover(int appId) const {
    return m_ownedCoverOverride.value(appId);
}

void VortexBridge::ownedSteamCoverFailed(int appId, QString url) {
    if (appId <= 0 || url.isEmpty())
        return;
    const QString header = steamArtUrl(appId, QStringLiteral("header.jpg"));
    if (url == header)
        return;   // the end of the chain: the card says NO ART

    // Anything but Steam's own library cover -- SteamGridDB's grid, or a file
    // under Images/ -- would not load: Steam's header is all that is left.
    // Not cached, so it is tried again next launch.
    const QString primary = steamArtUrl(appId, QStringLiteral("library_600x900.jpg"));
    if (url != primary) {
        setOwnedSteamCover(appId, header, false, false);

        // The grid owned_steam_art.json keeps serving: if SteamGridDB's CDN
        // says it is gone, ask SteamGridDB for another rather than showing a
        // dead link every launch.
        const QVariantMap cached = m_ownedArtCache.value(appId);
        if (!cached.value("fromSgdb").toBool() || cached.value("cover").toString() != url
            || m_ownedArtDeadChecked.contains(url))
            return;
        m_ownedArtDeadChecked.insert(url);

        if (!m_network)
            m_network = new QNetworkAccessManager(this);
        QNetworkRequest request { QUrl(url) };
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                             QNetworkRequest::NoLessSafeRedirectPolicy);
        QNetworkReply *reply = m_network->head(request);
        connect(reply, &QNetworkReply::finished, this, [this, reply, appId, url]() {
            reply->deleteLater();
            const QNetworkReply::NetworkError error = reply->error();
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (error == QNetworkReply::NoError && status == 200)
                return;   // there: header.jpg for this session, the grid next
            if (!isDefinitiveMiss(error)) {
                m_ownedArtDeadChecked.remove(url);
                return;
            }
            const auto it = m_ownedArtCache.find(appId);
            if (it == m_ownedArtCache.end() || it.value().value("cover").toString() != url)
                return;

            // A stub, like liveArtFailed()'s: no cover and no age, so it is
            // not fresh, and the dead grid is not taken back.
            QStringList dead = it.value().value("deadUrls").toStringList();
            if (!dead.contains(url))
                dead << url;
            QVariantMap stub;
            stub["deadUrls"] = dead;
            stub["fromSgdb"] = false;
            stub["at"]       = 0;
            it.value() = stub;
            saveOwnedArtCache();

            vlog::line("Artwork", "Steam app " + std::to_string(appId)
                                  + ": cached SteamGridDB grid is gone, asking again");
            m_ownedArtAsked.insert(appId);
            m_ownedArtQueue.append(appId);
            pumpOwnedArtLookups();
        });
        return;
    }

    if (m_ownedArtAsked.contains(appId))
        return;
    m_ownedArtAsked.insert(appId);

    // An image that would not load says nothing about why. Only Steam saying
    // the file is not there sends the game to SteamGridDB; offline, the card
    // stays as it is and the next failure asks again.
    if (!m_network)
        m_network = new QNetworkAccessManager(this);
    QNetworkRequest request { QUrl(primary) };
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkReply *reply = m_network->head(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, appId]() {
        reply->deleteLater();
        const QNetworkReply::NetworkError error = reply->error();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (error == QNetworkReply::NoError && status == 200)
            return;   // it is there: a decode hiccup, not a missing cover
        if (!isDefinitiveMiss(error)) {
            m_ownedArtAsked.remove(appId);
            return;
        }
        m_ownedArtQueue.append(appId);
        pumpOwnedArtLookups();
    });
}

// Same cap as live art: a library of old games can fail a dozen covers at once.
void VortexBridge::pumpOwnedArtLookups() {
    while (m_ownedArtRunning < kMaxLiveArtWorkers && !m_ownedArtQueue.isEmpty()) {
        ++m_ownedArtRunning;
        const int appId = m_ownedArtQueue.takeFirst();

        // Blocking WinHTTP, so off the UI thread like pumpLiveArtwork().
        QThread *thread = QThread::create([this, appId]() {
            const SgdbArtUrls sgdb = steamgriddb_grid_url_for_steam_app(appId);
            const QString answer = QString::fromStdString(sgdb.grid);
            const bool reachable = sgdb.reachable;
            QMetaObject::invokeMethod(this, [this, appId, answer, reachable]() {
                --m_ownedArtRunning;
                // A grid found dead before counts as none: header.jpg, and a
                // week before SteamGridDB is asked again.
                const QStringList dead =
                    m_ownedArtCache.value(appId).value("deadUrls").toStringList();
                const QString grid = dead.contains(answer) ? QString() : answer;
                if (!grid.isEmpty())
                    setOwnedSteamCover(appId, grid, true, true);
                else
                    // SteamGridDB unreachable: header.jpg for now, uncached,
                    // so the next launch asks it again.
                    setOwnedSteamCover(appId,
                                       steamArtUrl(appId, QStringLiteral("header.jpg")),
                                       reachable, false);
                pumpOwnedArtLookups();
            }, Qt::QueuedConnection);
        });
        connect(thread, &QThread::finished, thread, &QThread::deleteLater);
        thread->start();
    }
}

// In place and through artRevision, like updateGameRow(): ownedSteamGamesChanged
// would hand the grid a new array and throw away the scroll position.
void VortexBridge::setOwnedSteamCover(int appId, const QString &url, bool definitive,
                                      bool fromSgdb) {
    m_ownedCoverOverride.insert(appId, url);
    if (definitive) {
        QVariantMap entry;
        entry["cover"]    = url;
        entry["fromSgdb"] = fromSgdb;
        entry["at"]       = QDateTime::currentSecsSinceEpoch();
        const QVariant dead = m_ownedArtCache.value(appId).value("deadUrls");
        if (dead.isValid())
            entry["deadUrls"] = dead;
        m_ownedArtCache.insert(appId, entry);
        saveOwnedArtCache();
    }
    vlog::line("Artwork", "Steam app " + std::to_string(appId) +
                          ": no library_600x900.jpg, using " +
                          (fromSgdb ? "SteamGridDB's grid" : "Steam's header.jpg"));

    for (QVariant &entry : m_ownedSteamGames) {
        QVariantMap row = entry.toMap();
        if (row.value("appid").toInt() != appId)
            continue;
        row["coverPath"] = url;
        entry = row;
    }
    scheduleArtNotify();
}

// Asks SteamLogin.qml to read the client's account's session when it has one
// and there is a reason to: the toggle is on, or the caller insists (a fresh
// sign-in, an account switch). A library rarely changes, so between scans it
// is asked at most every ten minutes. SteamLogin.qml runs one read at a time.
//
// A session marked ended is still asked, at the same pace: it may only have
// been offline or between cookies, and nothing else would ever notice it is
// back.
void VortexBridge::requestOwnedSteamRefresh(bool force, const QString &trigger) {
    const std::string why = "[" + trigger.toStdString() + "] ";
    const QJsonObject session = activeSteamSession();
    if (session.isEmpty()) {
        // The sign-in from before per-account sessions may be this account's.
        if (!m_steamLegacyProfile.isEmpty() && !m_steamLegacyAsked) {
            m_steamLegacyAsked = true;
            vlog::line("SteamOwned", why + "no session for the client's account -- "
                                     "checking the sign-in from before per-account sessions");
            setSteamOwnedInFlight(true);
            emit steamTokenWanted(m_steamLegacyProfile);
            return;
        }
        vlog::line("SteamOwned", why + "skipped: not signed in to the Steam client's account");
        return;
    }
    // A forced ask (an account switch, the button) still goes: SteamLogin.qml
    // queues it behind the running read.
    if (m_steamOwnedInFlight && !force) {
        vlog::line("SteamOwned", why + "skipped: a read is already running (" +
                                 std::to_string(m_steamOwnedRequestClock.elapsed() / 1000) + " s)");
        return;
    }
    constexpr qint64 kMinIntervalMs = 10 * 60 * 1000;
    const bool ended = session.value("state").toString() != QLatin1String("ok");
    if (!force) {
        if (ended) {
            if (m_steamAskClock.isValid() && m_steamAskClock.elapsed() < kMinIntervalMs) {
                vlog::line("SteamOwned", why + "skipped: session ended, last checked " +
                                         std::to_string(m_steamAskClock.elapsed() / 60000) +
                                         " min ago (every 10 min at most)");
                return;
            }
        } else {
            if (!m_showUninstalled) {
                vlog::line("SteamOwned", why + "skipped: NOT INSTALLED is off");
                return;
            }
            if (m_ownedFetchClock.isValid() && m_ownedFetchClock.elapsed() < kMinIntervalMs) {
                vlog::line("SteamOwned", why + "skipped: last fetch was " +
                                         std::to_string(m_ownedFetchClock.elapsed() / 60000) +
                                         " min ago (every 10 min at most)");
                return;
            }
        }
    }
    m_steamAskClock.start();
    m_steamOwnedTrigger = trigger;
    vlog::line("SteamOwned", why + (ended ? "session had ended -- checking whether it is back"
                                          : "asking Steam's store proxy for the owned and family lists")
                             + (force ? " (forced)" : ""));
    setSteamOwnedInFlight(true);
    emit steamTokenWanted(session.value("profile").toString());
}

// ── Owned-list refreshes beyond the scan ──────────────────────────────────
// Startup, timer, window focus and the refresh button all come through here.
// A store is asked only with a live sign-in: no sign-in popup, no read of an
// ended Steam session, and the reason is logged when one is skipped.

bool VortexBridge::steamOwnedSignedIn(QString *why) const {
    if (m_steamActiveId == 0) {
        *why = QStringLiteral("the Steam client isn't signed in to an account");
        return false;
    }
    const QJsonObject session = activeSteamSession();
    if (session.isEmpty()) {
        *why = QStringLiteral("not signed in to the Steam client's account here");
        return false;
    }
    if (session.value("state").toString() != QLatin1String("ok")) {
        *why = QStringLiteral("the Steam sign-in here has ended");
        return false;
    }
    return true;
}

void VortexBridge::refreshOwnedStores(const QString &trigger, bool force, bool steam, bool epic) {
    const std::string tag = "[" + trigger.toStdString() + "] ";
    QString why;
    if (steam) {
        if (steamOwnedSignedIn(&why))
            requestOwnedSteamRefresh(force, trigger);
        else
            vlog::line("SteamOwned", tag + "skipped: " + why.toStdString());
    }
    if (epic) {
        if (epicOwnedSignedIn(&why))
            requestOwnedEpicRefresh(force, trigger);
        else
            vlog::line("EpicOwned", tag + "skipped: " + why.toStdString());
    }
}

void VortexBridge::refreshOwnedLibraries() {
    vlog::line("Owned", "refresh button pressed");
    refreshOwnedStores(QStringLiteral("refresh button"), true, true, true);
}

void VortexBridge::ownedStartupRefresh() {
    // Epic's startup fetch is started from initEpic(), which needs no UI.
    refreshOwnedStores(QStringLiteral("startup"), false, true, false);
}

void VortexBridge::steamOwnedReadFinished(QString outcome) {
    if (!m_steamOwnedInFlight) {
        // A read the sign-in popup started by itself.
        vlog::line("SteamOwned", "read over: " + outcome.toStdString());
        return;
    }
    setSteamOwnedInFlight(false, outcome);
}

void VortexBridge::setSteamOwnedInFlight(bool on, const QString &why) {
    if (on) {
        m_steamOwnedRequestClock.start();
        if (m_steamOwnedTimeout) m_steamOwnedTimeout->start();
    } else {
        if (!m_steamOwnedInFlight)
            return;
        if (m_steamOwnedTimeout) m_steamOwnedTimeout->stop();
        vlog::line("SteamOwned", "read over after " +
                                 std::to_string(m_steamOwnedRequestClock.elapsed()) + " ms" +
                                 (why.isEmpty() ? std::string() : ": " + why.toStdString()));
    }
    m_steamOwnedInFlight = on;
    noteOwnedRefreshing();
}

void VortexBridge::noteOwnedRefreshing() {
    const bool now = ownedRefreshing();
    if (now == m_ownedRefreshingShown)
        return;
    m_ownedRefreshingShown = now;
    vlog::line("Owned", now ? "refreshing: on" : "refreshing: off");
    emit ownedRefreshingChanged();
}

void VortexBridge::setShowUninstalled(bool enabled) {
    if (enabled == m_showUninstalled)
        return;
    m_showUninstalled = enabled;
    saveSettings();
    emit showUninstalledChanged();
    if (enabled) {
        requestOwnedSteamRefresh(false, QStringLiteral("NOT INSTALLED turned on"));
        requestOwnedEpicRefresh(false, QStringLiteral("NOT INSTALLED turned on"));
        queueMetadataFill();
    }
}

void VortexBridge::setSteamPageResult(QString steamId, QVariantMap data, QObject *profile) {
    auto *webProfile = qobject_cast<QQuickWebEngineProfile *>(profile);
    const QString profileName = webProfile ? webProfile->storageName() : QString();
    bool idOk = false;
    const unsigned long long sub = steamId.trimmed().toULongLong(&idOk);

    // Whose session this profile holds, as far as is known.
    QString owner;
    for (auto it = m_steamSessions.constBegin(); it != m_steamSessions.constEnd(); ++it) {
        if (!profileName.isEmpty()
            && it.value().toObject().value("profile").toString() == profileName) {
            owner = it.key();
            break;
        }
    }
    const bool legacy = !m_steamLegacyProfile.isEmpty() && profileName == m_steamLegacyProfile;
    const auto markEnded = [this](const QString &key) {
        QJsonObject session = m_steamSessions.value(key).toObject();
        if (session.isEmpty() || session.value("state").toString() != QLatin1String("ok"))
            return false;
        session["state"] = QStringLiteral("expired");
        m_steamSessions[key] = session;
        return true;
    };

    if (!idOk || sub == 0) {
        if (legacy) {
            m_steamLegacyProfile.clear();
            saveSettings();
            vlog::line("Steam", "The sign-in from before per-account sessions has ended");
        } else if (!owner.isEmpty() && markEnded(owner)) {
            saveSettings();
            vlog::line("Steam", "Store session is signed out or expired");
        }
        emit steamAccountChanged();
        return;
    }

    const QString key = steamKey(sub);
    if (legacy) {
        // The old single profile turns out to be this account's: it becomes
        // its session, with the cached lists that were always its own.
        m_steamLegacyProfile.clear();
        if (!m_steamSessions.contains(key)) {
            QJsonObject session;
            session["profile"] = profileName;
            session["state"]   = QStringLiteral("ok");
            m_steamSessions[key] = session;
            std::error_code ec;
            for (const auto &[from, to] : { std::pair{ ownedSteamCachePath(0), ownedSteamCachePath(sub) },
                                            std::pair{ familySteamCachePath(0), familySteamCachePath(sub) } }) {
                if (!fs::exists(to, ec))
                    fs::rename(from, to, ec);
                else
                    fs::remove(from, ec);
            }
            vlog::line("Steam", std::string("Matched the earlier sign-in to its Steam account (")
                                + (sub == m_steamActiveId ? "the client's" : "not the client's")
                                + ")");
            if (sub == m_steamActiveId) {
                loadSteamCachesFor(sub);
                rebuildOwnedSteamGames();
                emit familyChanged();
            }
        } else if (webProfile) {
            webProfile->cookieStore()->deleteAllCookies();   // a second copy of a kept one
        }
        saveSettings();
    } else if (owner.isEmpty()) {
        // A fresh sign-in. Only the account Steam is on is kept: one signed
        // in by mistake would otherwise sit unseen until Steam switched to it.
        if (m_steamActiveId != 0 && sub != m_steamActiveId) {
            if (webProfile)
                webProfile->cookieStore()->deleteAllCookies();
            m_steamWrongAccount = true;
            vlog::line("Steam", "Signed in to a different account than the Steam client's -- not kept");
            emit steamAccountChanged();
            return;
        }
        QJsonObject session;
        session["profile"] = profileName;
        session["state"]   = QStringLiteral("ok");
        m_steamSessions[key] = session;
        saveSettings();
        vlog::line("Steam", "Signed in to the Steam client's account");
    } else if (owner != key) {
        // Signed in again in this account's profile, but as someone else.
        if (webProfile)
            webProfile->cookieStore()->deleteAllCookies();
        markEnded(owner);
        saveSettings();
        m_steamWrongAccount = true;
        vlog::line("Steam", "Signed in to a different account than the Steam client's -- not kept");
        emit steamAccountChanged();
        return;
    } else {
        QJsonObject session = m_steamSessions.value(key).toObject();
        if (session.value("state").toString() != QLatin1String("ok")) {
            session["state"] = QStringLiteral("ok");
            m_steamSessions[key] = session;
            saveSettings();
            vlog::line("Steam", "Store session is live again");
        }
    }

    m_steamWrongAccount = false;
    emit steamAccountChanged();
    // A session for another account (the old profile matched while Steam is
    // elsewhere) has nothing to show now; its list is fetched when Steam
    // switches to it.
    if (sub != m_steamActiveId)
        return;
    const unsigned long long accountId = sub;

    // What the page read through the store's API proxy (SteamLogin.qml).
    // Each list is replaced only when Steam answered it; otherwise the cached
    // one stays, and the status line says the owned list is stale.
    const QVariantMap owned = data.value("owned").toMap();
    if (owned.value("ok").toBool()) {
        for (const QVariant &tool : owned.value("tools").toList())
            vlog::item("SteamOwned", tool.toString().toStdString(), vlog::Status::Skipped,
                       "a Steam tool, not a game");
        const QVariantMap timing = owned.value("timing").toMap();
        if (!timing.isEmpty()) {
            std::string steps;
            for (const char *step : { "GetOwnedGames", "library list", "StoreBrowse.GetItems", "all" })
                if (timing.contains(QLatin1String(step)))
                    steps += (steps.empty() ? "" : ", ") + std::string(step) + " at " +
                             std::to_string(timing.value(QLatin1String(step)).toInt()) + " ms";
            vlog::line("SteamOwned", "in-page timing: " + steps);
        }
        // The store's library list, for the free licenses GetOwnedGames leaves out.
        const QVariantMap library = owned.value("library").toMap();
        if (library.isEmpty()) {
            vlog::line("SteamOwned", "library list: not read");
        } else if (!library.value("ok").toBool()) {
            vlog::line("SteamOwned", "library list: " + library.value("error").toString().toStdString() +
                                     " -- only GetOwnedGames' answer is used");
        } else {
            std::string counts;
            const QVariantMap byKind = library.value("counts").toMap();
            for (auto it = byKind.constBegin(); it != byKind.constEnd(); ++it)
                counts += (counts.empty() ? "" : ", ") + std::to_string(it.value().toInt()) + " " +
                          it.key().toStdString();
            const QVariantList added = library.value("added").toList();
            vlog::line("SteamOwned", "library list: " + std::to_string(library.value("total").toInt()) +
                                     " apps, " + std::to_string(library.value("checked").toInt()) +
                                     " not in GetOwnedGames -> " + std::to_string(added.size()) +
                                     " games added" + (counts.empty() ? "" : "; left out: " + counts));
            for (const QVariant &name : added)
                vlog::item("SteamOwned", name.toString().toStdString(), vlog::Status::Ok,
                           "owned per the store's library list (GetOwnedGames left it out)");
            const QVariantList unknown = library.value("unknown").toList();
            if (!unknown.isEmpty()) {
                std::string ids;
                for (const QVariant &id : unknown)
                    ids += (ids.empty() ? "" : " ") + std::to_string(id.toInt());
                vlog::line("SteamOwned", "library list: no store data (delisted or hidden) for " +
                                         std::to_string(unknown.size()) + " apps, left out: " + ids);
            }
            for (const QVariant &line : library.value("dropped").toList()) {
                const QString text = line.toString();
                const qsizetype cut = text.lastIndexOf(QStringLiteral(" -- "));
                vlog::item("SteamOwned", (cut > 0 ? text.left(cut) : text).toStdString(),
                           vlog::Status::Skipped,
                           cut > 0 ? "library list: " + text.mid(cut + 4).toStdString() + ", not a game"
                                   : std::string("library list: left out"));
            }
        }
        QVariantList list;
        for (const QVariant &entry : owned.value("games").toList()) {
            const QVariantMap game = entry.toMap();
            const QString name = game.value("name").toString();
            const QString lower = name.toLower();
            if (game.value("appid").toInt() <= 0 || name.isEmpty()
                || lower.contains("proton") || lower.contains("runtime")
                || lower.contains("steamworks")) {
                if (!name.isEmpty())
                    vlog::item("SteamOwned", name.toStdString(), vlog::Status::Skipped,
                               "a Steam tool, not a game");
                continue;   // the tools fetch_steam_owned_games() always left out
            }
            QVariantMap row;
            row["appid"]           = game.value("appid").toInt();
            row["name"]            = name;
            row["playtimeMinutes"] = game.value("playtimeMinutes").toLongLong();
            row["lastPlayed"]      = game.value("lastPlayed").toLongLong();
            list << row;
        }
        saveOwnedSteamCache(accountId, list);
        vlog::line("Steam", "Owned games: " + std::to_string(list.size()));

        // What changed since the last list, by appid.
        QHash<int, QString> before, after;
        for (const QVariant &v : m_ownedSteamAll)
            before.insert(v.toMap().value("appid").toInt(), v.toMap().value("name").toString());
        for (const QVariant &v : list)
            after.insert(v.toMap().value("appid").toInt(), v.toMap().value("name").toString());
        int added = 0, removed = 0;
        for (auto it = after.constBegin(); it != after.constEnd(); ++it)
            if (!before.contains(it.key())) {
                ++added;
                vlog::item("SteamOwned", it.value().toStdString(), vlog::Status::Ok,
                           "new in the owned list (appid " + std::to_string(it.key()) + ")");
            }
        for (auto it = before.constBegin(); it != before.constEnd(); ++it)
            if (!after.contains(it.key())) {
                ++removed;
                vlog::item("SteamOwned", it.value().toStdString(), vlog::Status::Skipped,
                           "no longer in the owned list (appid " + std::to_string(it.key()) + ")");
            }
        vlog::line("SteamOwned", "[" + m_steamOwnedTrigger.toStdString() + "] " +
                                 std::to_string(list.size()) + " owned games (" +
                                 std::to_string(added) + " new, " + std::to_string(removed) +
                                 " gone since the last list); cache written");
        m_ownedFetchError.clear();
        m_ownedFetchClock.start();
        m_ownedSteamAll = list;
    } else {
        m_ownedFetchError = owned.value("error").toString();
        if (m_ownedFetchError.isEmpty())
            m_ownedFetchError = QStringLiteral("Steam did not answer");
        vlog::line("Steam", "Owned games: " + m_ownedFetchError.toStdString());
        vlog::line("SteamOwned", "[" + m_steamOwnedTrigger.toStdString() + "] fetch failed: " +
                                 m_ownedFetchError.toStdString() + " -- keeping the cached list of " +
                                 std::to_string(m_ownedSteamAll.size()));
    }

    const QVariantMap family = data.value("family").toMap();
    if (family.value("ok").toBool()) {
        QVariantList apps;
        QVariantMap members;
        for (const QVariant &entry : family.value("apps").toList()) {
            const QVariantMap app = entry.toMap();
            const QVariantList owners = app.value("ownerIds").toList();
            QVariantMap row;
            row["appid"]           = app.value("appid").toInt();
            row["name"]            = app.value("name").toString();
            row["ownerIds"]        = owners;
            row["playtimeMinutes"] = app.value("playtimeMinutes").toLongLong();
            row["lastPlayed"]      = app.value("lastPlayed").toLongLong();
            apps << row;
            for (const QVariant &owner : owners)
                members.insert(owner.toString(), QString());   // names: none to be had
        }
        saveFamilySteamCache(accountId, apps, members);
        m_familySteamAll = apps;
        m_familyMembers  = members;
        emit familyChanged();
        if (!family.value("inGroup").toBool())
            vlog::line("Steam", "Family: not in a family group");
        else
            vlog::line("Steam", "Family: group present, " + std::to_string(apps.size()) +
                                    " shared apps from " + std::to_string(members.size()) +
                                    " lending members");
    } else if (family.contains("error")) {
        vlog::line("Steam", "Family: " + family.value("error").toString().toStdString()
                            + " -- keeping the cached list");
    }

    rebuildOwnedSteamGames();
    emit steamAccountChanged();
}

void VortexBridge::signOutSteam(QObject *profile) {
    // Local sign-out of the client's account: its session's cookies go, so
    // nothing on this machine can act as it any more. Other accounts' stay.
    if (auto *webProfile = qobject_cast<QQuickWebEngineProfile *>(profile))
        webProfile->cookieStore()->deleteAllCookies();

    if (m_steamActiveId != 0)
        m_steamSessions.remove(steamKey(m_steamActiveId));
    m_steamWrongAccount = false;
    m_ownedFetchError.clear();
    m_ownedFetchClock.invalidate();
    m_steamAskClock.invalidate();
    m_ownedSteamAll.clear();
    saveOwnedSteamCache(m_steamActiveId, {});
    m_familySteamAll.clear();
    m_familyMembers.clear();
    saveFamilySteamCache(m_steamActiveId, {}, {});
    emit familyChanged();
    saveSettings();
    rebuildOwnedSteamGames();
    emit steamAccountChanged();
}

void VortexBridge::logSteam(QString message) {
    vlog::line("Steam", "(ui) " + message.toStdString());
}

// fromLocalFile, not a hand-built "file:///" string, so a '#' or '%' in the
// path is escaped instead of being read as a fragment or an escape.
bool VortexBridge::openInstallFolder(QString path) {
    // An emulated game's ROM, shown selected in its folder. Explorer wants the
    // quotes around the path alone. As a normal argument QProcess puts them
    // around "/select," too when the path has a space, and Explorer then opens
    // Documents instead.
    if (!path.isEmpty() && QFileInfo(path).isFile()) {
        QProcess explorer;
        explorer.setProgram(QStringLiteral("explorer.exe"));
        explorer.setNativeArguments(QStringLiteral("/select,\"") + QDir::toNativeSeparators(path)
                                    + QLatin1Char('"'));
        return explorer.startDetached();
    }
    if (path.isEmpty() || !QFileInfo(path).isDir())
        return false;
    return QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// setGameExecutable â€” overrule the scanner's pick of which .exe a local game
// runs.
//
// exe_cache.txt is the scanner's own record and it is last-line-wins (see
// scan_directory_for_games), so appending one line is all it takes for the
// choice to survive every later scan. The in-memory row is patched as well so
// Play uses the new exe straight away, in place for the same scroll-position
// reason as updatePreference().
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
QString VortexBridge::setGameExecutable(QString installDir, QString exeUrl) {
    const QUrl url(exeUrl);
    const QString exe = url.isLocalFile() ? url.toLocalFile() : exeUrl;
    const QFileInfo info(exe);
    if (exe.isEmpty() || !info.isFile()
        || info.suffix().compare("exe", Qt::CaseInsensitive) != 0)
        return QString();

    for (int i = 0; i < static_cast<int>(m_internalGames.size()); ++i) {
        BridgeGame &bg = m_internalGames[i];
        if (bg.source != "Local"
            || QString::compare(QString::fromStdString(bg.installDir.string()),
                                installDir, Qt::CaseInsensitive) != 0)
            continue;

        const fs::path exePath =
            QDir::toNativeSeparators(info.absoluteFilePath()).toStdString();

        std::ofstream out(app_data_path("exe_cache.txt"), std::ios::app);
        if (!out.is_open())
            return QString();
        out << bg.installDir.string() << "=" << exePath.string() << "\n";
        out.close();

        bg.gamePath = exePath;
        const QString newPath = QString::fromStdString(exePath.string());
        if (i < m_gameList.size()) {
            QVariantMap row = m_gameList[i].toMap();
            row["gamePath"] = newPath;
            m_gameList[i] = row;
            invalidateGameIndex();
        }
        vlog::line("Library", bg.name + " now launches " + exePath.string());
        updateWatchlist();
        return newPath;
    }
    return QString();
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// renameGame â€” the user's title becomes the game's name from here on.
//
// Two halves. Synchronously: record the override, retitle the row in place and
// carry the heart across, so the page and the grid show the new name at once.
// Then, off the UI thread: resolve the new title against IGDB and fetch its
// SteamGridDB art, which is the reason to rename at all -- and once that lands,
// move the playtime if the new IGDB id changed the key it is filed under.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€

// Moves a heart from one title to another; preferences.json is keyed by name.
static void moveFavorite(const std::string &from, const std::string &to) {
    if (from == to || get_game_preference(from) <= 0.0) return;
    toggle_game_preference(from, 1.0);   // matches the current score: clears it
    if (get_game_preference(to) <= 0.0)
        toggle_game_preference(to, 1.0);
}

bool VortexBridge::renameGame(QString installDir, QString newName) {
    // The scan holds its own copy of every row and writes them back by
    // position; a rename under it would be overwritten by the old title.
    if (m_isLoading || installDir.isEmpty())
        return false;

    int index = -1;
    for (int i = 0; i < static_cast<int>(m_internalGames.size()); ++i) {
        if (QString::compare(QString::fromStdString(m_internalGames[i].installDir.string()),
                             installDir, Qt::CaseInsensitive) == 0) {
            index = i;
            break;
        }
    }
    if (index < 0)
        return false;

    BridgeGame &bg = m_internalGames[index];
    std::string name = newName.simplified().toStdString();
    // Empty, or the scanned title typed back in, is a revert.
    const bool revert = name.empty() || name == bg.scannedName;
    if (revert)
        name = bg.scannedName.empty() ? bg.name : bg.scannedName;
    if (name == bg.name && (revert ? bg.customName.empty() : bg.customName == name))
        return true;   // nothing to do

    if (!appendNameOverride(bg.installDir, revert ? std::string() : name))
        return false;

    const std::string oldName = bg.name;
    const std::string oldKey  = makePtKey(bg);
    bg.name       = name;
    bg.customName = revert ? std::string() : name;
    moveFavorite(oldName, name);

    if (index < m_gameList.size())
        m_gameList[index] = buildGameMap(bg);
    invalidateGameIndex();
    updateWatchRunning();
    scheduleArtNotify();
    emit favoritesChanged();
    emit gameRowChanged(installDir);
    vlog::line("Library", oldName + " renamed to " + name
                          + (revert ? " (scanned name restored)" : ""));

    ++m_renamesInFlight;
    const BridgeGame snapshot   = bg;
    const fs::path   imagesRoot = m_baseDir / "Images";
    QThread *thread = QThread::create([this, snapshot, imagesRoot, oldKey, installDir]() {
        BridgeGame resolved = snapshot;
        resolveIgdb(resolved);

        ensure_steamgriddb_images(
            std::vector<SgdbArtRequest>{ artRequestOf(resolved) },
            imagesRoot.string());
        if (resolved.source == "Steam" && resolved.appid > 0)
            ensure_steam_hero_fallback({ { resolved.name, resolved.appid } },
                                       imagesRoot.string());

        QMetaObject::invokeMethod(this, [this, resolved, oldKey, installDir]() {
            --m_renamesInFlight;

            int at = -1;
            for (int i = 0; i < static_cast<int>(m_internalGames.size()); ++i) {
                if (QString::compare(QString::fromStdString(m_internalGames[i].installDir.string()),
                                     installDir, Qt::CaseInsensitive) == 0) {
                    at = i;
                    break;
                }
            }

            // A later rename of the same game supersedes this one; its own
            // completion does the bookkeeping for the title that stuck.
            if (at >= 0 && m_internalGames[at].customName == resolved.customName) {
                BridgeGame &live = m_internalGames[at];
                const std::string shownName = live.name;
                live.igdb_id = resolved.igdb_id;
                live.name    = resolved.name;   // a revert can take IGDB's spelling
                moveFavorite(shownName, live.name);

                const std::string newKey = makePtKey(live);
                m_watch->rekey(live.installDir, newKey, live.name);
                rekey_play_stats(oldKey, newKey, live.name);
                if (newKey != oldKey)
                    dropPlayedKey(QString::fromStdString(oldKey));

                if (at < m_gameList.size())
                    m_gameList[at] = buildGameMap(live);
                invalidateGameIndex();
                syncPlayedLedger();
                updateWatchRunning();
                scheduleArtNotify();
                emit favoritesChanged();
                emit gameRowChanged(installDir);
                loadRecommendations();
            }
            updateWatchlist();

            if (m_renamesInFlight == 0 && m_rescanQueued) {
                m_rescanQueued = false;
                loadGames();
            }
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
    return true;
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// setPlaytime â€” hours the user played where Vortex could not see.
//
// The figure lands in the stats file's baseline, never in playtime_sessions.log:
// the log stays a record of sessions Vortex actually watched. The recommender
// reads the baseline through installed_games.txt and turns it into synthetic
// sessions in the database, so the edit shapes recommendations the same way
// Steam's imported history does.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
bool VortexBridge::setPlaytime(QString installDir, int hours, int minutes) {
    // A scan writes stats rows (the Steam import) and a rename moves them to a
    // new key; an edit under either could land on the wrong row or be undone.
    if (m_isLoading || m_renamesInFlight > 0 || installDir.isEmpty()
        || hours < 0 || minutes < 0)
        return false;

    int index = -1;
    for (int i = 0; i < static_cast<int>(m_internalGames.size()); ++i) {
        if (QString::compare(QString::fromStdString(m_internalGames[i].installDir.string()),
                             installDir, Qt::CaseInsensitive) == 0) {
            index = i;
            break;
        }
    }
    if (index < 0)
        return false;

    const BridgeGame &bg = m_internalGames[index];
    const QString name = QString::fromStdString(bg.name);
    // A PLAY records its run on exit; the edit would be computed against a
    // total about to change.
    if (launchingGames().contains(name) || playRunningGames().contains(name))
        return false;
    // The page is showing Steam's live figure, which nothing here can change.
    if (use_steam_playtime() && bg.source == "Steam")
        return false;
    // One started outside may never close (Wallpaper Engine), so it is saved
    // up to now instead, and timing carries on from here.
    m_watch->split(makePtKey(bg));

    const long long target = static_cast<long long>(hours) * 3600
                             + static_cast<long long>(minutes) * 60;
    const long long result = set_manual_playtime(makePtKey(bg), bg.name, target);

    if (index < m_gameList.size())
        m_gameList[index] = buildGameMap(bg);
    invalidateGameIndex();
    syncPlayedLedger();
    emit gameRowChanged(installDir);
    vlog::line("Library", "playtime of " + bg.name + " set to "
                          + formatPlaytimeLabel(result).toStdString()
                          + (result > target ? " (floor: time Vortex recorded)" : ""));

    // installed_games.txt carries the baseline to the database; the sync turns
    // it into sessions, and only then can a re-rank see it.
    resyncPlayData();
    return true;
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// removeFromLibrary â€” take a game out of the launcher, leave it on the disk.
//
// The record is written first and the lists are corrected second, because the
// record is what makes the removal survive the next scan; a list that is right
// now and wrong after a restart would be the worse half to get.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
void VortexBridge::removeFromLibrary(QString name, QString installDir) {
    if (name.isEmpty() && installDir.isEmpty())
        return;

    // Find the live row so the record carries every key that can identify the
    // game later -- installDir alone is what a QML card knows, but appid is
    // what survives a Steam library being moved.
    int index = -1;
    for (int i = 0; i < static_cast<int>(m_internalGames.size()); ++i) {
        const BridgeGame &bg = m_internalGames[i];
        if (!installDir.isEmpty()
            && QString::compare(QString::fromStdString(bg.installDir.string()),
                                installDir, Qt::CaseInsensitive) == 0) {
            index = i;
            break;
        }
        if (index < 0 && !name.isEmpty()
            && QString::compare(QString::fromStdString(bg.name), name,
                                Qt::CaseInsensitive) == 0)
            index = i;                       // keep looking for an installDir hit
    }

    QVariantMap record;
    record["name"]       = name;
    record["installDir"] = installDir;
    record["appid"]      = 0;
    record["source"]     = QString();
    if (index >= 0) {
        const BridgeGame &bg = m_internalGames[index];
        if (name.isEmpty())       record["name"] = QString::fromStdString(bg.name);
        if (installDir.isEmpty())
            record["installDir"] = QString::fromStdString(bg.installDir.string());
        record["appid"]  = bg.appid;
        record["source"] = QString::fromStdString(bg.source);
    }
    record["removedAt"] = QDateTime::currentSecsSinceEpoch();

    m_removed << record;
    saveRemovedGames();
    emit removedGamesChanged();
    vlog::line("Library", "removed " + record["name"].toString().toStdString()
                          + " (files left in place)");

    // A scan in flight holds its own copy of the game vector and writes rows
    // back by position, so pulling one out from under it would send the rest of
    // its updates to the wrong cards. Let the scan finish and rescan after it;
    // the queue for exactly this already exists.
    if (m_isLoading) {
        m_rescanQueued = true;
        return;
    }

    if (index >= 0) {
        m_internalGames.erase(m_internalGames.begin() + index);
        updateWatchlist();
    }

    // Rebuilds m_gameList from the (now shorter) vector, keeping the two
    // index-parallel, and emits gameListChanged + favoritesChanged.
    refreshGameList();
    emit playedGamesChanged();
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// restoreToLibrary â€” put one back.
//
// A full rescan rather than a list rebuild: the game is not in m_internalGames
// any more, and the disk is the only place its install directory, appid and
// artwork can be read from again.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
void VortexBridge::restoreToLibrary(QString name) {
    if (name.isEmpty()) return;

    const std::string canonical = make_canonical(name.toStdString());
    bool changed = false;
    for (int i = m_removed.size() - 1; i >= 0; --i) {
        const QString stored = m_removed[i].toMap().value("name").toString();
        if (stored.isEmpty()
            || make_canonical(stored.toStdString()) != canonical)
            continue;
        m_removed.removeAt(i);
        changed = true;
    }
    if (!changed) return;

    saveRemovedGames();
    emit removedGamesChanged();
    vlog::line("Library", "restored " + name.toStdString());
    loadGames();
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// updatePreference â€” updates preferences.json via the engine, then does a
// lightweight refresh so the favourite state updates immediately.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
double VortexBridge::updatePreference(QString name, double score) {
    double newStatus = toggle_game_preference(name.toStdString(), score);
    updateFavoriteSnapshot(name, newStatus > 0.0);

    // One field on one row changed, so patch it in place rather than calling
    // refreshGameList(). Same reasoning as updateGameRow(): rebuilding
    // m_gameList emits gameListChanged, the library grid binds to that array,
    // and GridView answers a new array by dropping the scroll position -- so
    // hearting a game halfway down the library threw the user back to the top.
    // favoriteGames() reads `status` straight off these rows, and its notify is
    // favoritesChanged, so the Favorites tab and the heart still update at once.
    for (int i = 0; i < m_gameList.size(); ++i) {
        QVariantMap row = m_gameList[i].toMap();
        if (QString::compare(row.value("name").toString(), name,
                             Qt::CaseInsensitive) == 0) {
            row["status"] = newStatus;
            m_gameList[i] = row;
            invalidateGameIndex();
            break;
        }
    }
    emit favoritesChanged();
    // Deliberately no loadRecommendations(): hearting does change the profile,
    // but reshuffling the list the instant you tap the heart is the same
    // unasked-for movement as reloading on a tab switch. The new weight is
    // picked up on the next real refresh. Same precedent as toggleWishlist().
    return newStatus;
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// resetPreferences â€” clears the whole taste profile in one action.
//
// preferences.json is the recommender's only favourite input
// (analytics/recommend.py::load_favorites reads it directly rather than going
// through Postgres), so emptying it is all that "start fresh" requires. The
// snapshots go with it: they exist purely to render unowned favourites, and
// with no favourites left there is nothing for them to render.
//
// Playtime, launch history and the wishlist are deliberately untouched â€” the
// button resets likes, not the library.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
int VortexBridge::resetPreferences() {
    const int cleared = clear_game_preferences();

    if (!m_favoriteSnapshots.isEmpty()) {
        m_favoriteSnapshots.clear();
        saveFavoriteSnapshots();
    }

    refreshGameList();   // clears every heart and empties the Favorites tab

    // The one place a preference change reloads immediately: the user asked
    // for a fresh start, so leaving picks that were ranked from the profile
    // just deleted would be the opposite of the request.
    loadRecommendations();
    return cleared;
}

QVariantList VortexBridge::localDirectories() const {
    QVariantList list;
    for (const fs::path &dir : readLocalGameDirectories(m_baseDir))
        list.append(QString::fromStdString(dir.string()));
    return list;
}

void VortexBridge::refreshLocalDirectories() {
    emit localDirectoriesChanged();
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// Switch emulators -- the Settings > Emulators page.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
QVariantList VortexBridge::switchEmulators() const {
    QVariantList list;
    const SwitchEmulator *def = m_switch.emulator_for(std::string());
    for (const SwitchEmulator &e : m_switch.emulators) {
        std::error_code ec;
        QVariantMap row;
        row["id"]        = QString::fromStdString(e.id);
        row["brand"]     = QString::fromStdString(e.brand);
        row["version"]   = QString::fromStdString(e.version);
        row["exe"]       = QString::fromStdString(e.exe.u8string());
        row["isDefault"] = def && def->id == e.id;
        row["missing"]   = !fs::exists(e.exe, ec);
        list.append(row);
    }
    return list;
}

QVariantList VortexBridge::switchRomFolders() const {
    QVariantList list;
    for (const SwitchRomDir &dir : switch_rom_dirs(m_switch)) {
        std::error_code ec;
        QVariantMap row;
        row["path"]    = QString::fromStdString(dir.path.u8string());
        row["from"]    = QString::fromStdString(dir.from);
        row["deep"]    = dir.deep;
        row["missing"] = !fs::is_directory(dir.path, ec);
        list.append(row);
    }
    return list;
}

QVariantList VortexBridge::n3dsEmulators() const {
    QVariantList list;
    if (m_n3ds.emulator) {
        const N3dsEmulator &e = *m_n3ds.emulator;
        std::error_code ec;
        QVariantMap row;
        row["id"]      = QString::fromStdString(e.id);
        row["brand"]   = QString::fromStdString(e.brand);
        row["version"] = QString::fromStdString(e.version);
        row["exe"]     = QString::fromStdString(e.exe.u8string());
        row["missing"] = !fs::exists(e.exe, ec);
        list.append(row);
    }
    return list;
}

QVariantList VortexBridge::n3dsRomFolders() const {
    QVariantList list;
    for (const emu::RomDir &dir : n3ds_rom_dirs(m_n3ds)) {
        std::error_code ec;
        QVariantMap row;
        row["path"]    = QString::fromStdString(dir.path.u8string());
        row["from"]    = QString::fromStdString(dir.from);
        row["deep"]    = dir.deep;
        row["missing"] = !fs::is_directory(dir.path, ec);
        list.append(row);
    }
    return list;
}

void VortexBridge::saveN3dsSettings() {
    if (!save_n3ds_settings(m_n3ds))
        vlog::line("3DS", "could not save 3ds_emulator.txt");
    emit n3dsEmulatorChanged();
}

void VortexBridge::removeN3dsEmulator() {
    if (!m_n3ds.emulator)
        return;
    vlog::line("3DS", "emulator removed: " + m_n3ds.emulator->exe.u8string());
    m_n3ds.emulator.reset();
    saveN3dsSettings();
}

void VortexBridge::saveSwitchSettings() {
    if (!save_switch_settings(m_switch))
        vlog::line("Switch", "could not save switch_emulators.txt");
    emit switchEmulatorsChanged();
}

void VortexBridge::scanSwitchEmulators(QString folderUrl) {
    if (m_switchScanning)
        return;
    const QUrl url(folderUrl);
    const QString folder = url.isLocalFile() ? url.toLocalFile() : folderUrl;
    if (folder.isEmpty())
        return;
    m_switchScanning = true;
    emit switchEmulatorsChanged();

    QThread *thread = QThread::create([this, folder]() {
        const fs::path root(folder.toStdWString());
        const std::vector<SwitchEmulator> found = scan_for_switch_emulators(root);
        const std::vector<N3dsEmulator> found3ds = scan_for_n3ds_emulators(root);
        const std::vector<DsEmulator> foundDs = scan_for_ds_emulators(root);
        const std::vector<Ps2Emulator> foundPs2 = scan_for_ps2_emulators(root);
        const std::vector<Ps1Emulator> foundPs1 = scan_for_ps1_emulators(root);
        const std::vector<N64Emulator> foundN64 = scan_for_n64_emulators(root);
        const std::vector<NesEmulator> foundNes = scan_for_nes_emulators(root);
        const std::vector<SnesEmulator> foundSnes = scan_for_snes_emulators(root);
        const std::vector<A2600Emulator> foundA2600 = scan_for_a2600_emulators(root);
        const std::vector<A5200Emulator> foundA5200 = scan_for_a5200_emulators(root);
        const std::vector<A7800Emulator> foundA7800 = scan_for_a7800_emulators(root);
        const std::vector<JaguarEmulator> foundJaguar = scan_for_jaguar_emulators(root);
        const std::vector<GenesisEmulator> foundGenesis = scan_for_genesis_emulators(root);
        const std::vector<SaturnEmulator> foundSaturn = scan_for_saturn_emulators(root);
        const std::vector<DreamcastEmulator> foundDreamcast = scan_for_dreamcast_emulators(root);
        const std::vector<CdiEmulator> foundCdi = scan_for_cdi_emulators(root);
        const std::vector<GbEmulator> foundGb = scan_for_gb_emulators(root);
        const std::vector<GcEmulator> foundGc = scan_for_gc_emulators(root);
        const std::vector<WiiEmulator> foundWii = scan_for_wii_emulators(root);
        const std::vector<XboxEmulator> foundXbox = scan_for_xbox_emulators(root);
        const std::vector<Xbox360Emulator> foundX360 = scan_for_xbox360_emulators(root);
        const std::vector<Ps3Emulator> foundPs3 = scan_for_ps3_emulators(root);
        const std::vector<Ps4Emulator> foundPs4 = scan_for_ps4_emulators(root);
        const std::vector<VitaEmulator> foundVita = scan_for_vita_emulators(root);
        const std::vector<PspEmulator> foundPsp = scan_for_psp_emulators(root);
        const std::vector<WiiUEmulator> foundWiiU = scan_for_wiiu_emulators(root);
        QMetaObject::invokeMethod(this, [this, found, found3ds, foundDs, foundPs2, foundPs1,
                                         foundN64, foundNes, foundSnes, foundA2600, foundA5200, foundA7800, foundJaguar, foundGenesis, foundSaturn, foundDreamcast, foundCdi, foundGb, foundGc, foundWii,
                                         foundXbox, foundX360, foundPs3, foundPs4, foundPsp, foundVita, foundWiiU,
                                         folder]() {
            m_switchScanning = false;
            QStringList names;
            for (const SwitchEmulator &e : found) {
                add_switch_emulator(m_switch, e);
                names << QString::fromStdString(e.brand + (e.version.empty() ? "" : " " + e.version));
                vlog::line("Switch", "emulator found: " + e.brand + " " + e.version + " -- " +
                                         e.exe.u8string());
            }
            saveSwitchSettings();
            for (const N3dsEmulator &e : found3ds) {
                m_n3ds.emulator = e;
                names << QString::fromStdString(e.brand + (e.version.empty() ? "" : " " + e.version));
                vlog::line("3DS", "emulator found: " + e.brand + " " + e.version + " -- " +
                                      e.exe.u8string());
            }
            if (!found3ds.empty())
                saveN3dsSettings();
            for (const DsEmulator &e : foundDs) {
                add_ds_emulator(m_ds, e);
                names << QString::fromStdString(e.brand + (e.version.empty() ? "" : " " + e.version));
                vlog::line("DS", "emulator found: " + e.brand + " " + e.version + " -- " +
                                     e.exe.u8string());
            }
            if (!foundDs.empty())
                saveDsSettings();
            for (const Ps2Emulator &e : foundPs2) {
                add_ps2_emulator(m_ps2, e);
                names << QString::fromStdString(e.brand + (e.version.empty() ? "" : " " + e.version));
                vlog::line("PS2", "emulator found: " + e.brand + " " + e.version + " -- " +
                                      e.exe.u8string());
            }
            if (!foundPs2.empty())
                savePs2Settings();
            for (const Ps1Emulator &e : foundPs1) {
                add_ps1_emulator(m_ps1, e);
                names << QString::fromStdString(e.brand + (e.version.empty() ? "" : " " + e.version));
                vlog::line("PS1", "emulator found: " + e.brand + " " + e.version + " -- " +
                                      e.exe.u8string());
            }
            if (!foundPs1.empty())
                savePs1Settings();
            for (const N64Emulator &e : foundN64) {
                add_n64_emulator(m_n64, e);
                names << QString::fromStdString(e.brand + (e.version.empty() ? "" : " " + e.version));
                vlog::line("N64", "emulator found: " + e.brand + " " + e.version + " -- " +
                                      e.exe.u8string());
            }
            if (!foundN64.empty())
                saveN64Settings();
            for (const NesEmulator &e : foundNes) {
                add_nes_emulator(m_nes, e);
                names << QString::fromStdString(e.brand + (e.version.empty() ? "" : " " + e.version));
                vlog::line("NES", "emulator found: " + e.brand + " " + e.version + " -- " +
                                      e.exe.u8string());
            }
            if (!foundNes.empty())
                saveNesSettings();
            for (const A2600Emulator &e : foundA2600) {
                add_a2600_emulator(m_a2600, e);
                names << QString::fromStdString(e.brand + (e.version.empty() ? "" : " " + e.version));
                vlog::line("Atari 2600", "emulator found: " + e.brand + " " + e.version + " -- " +
                                      e.exe.u8string());
            }
            if (!foundA2600.empty())
                saveA2600Settings();
            for (const A5200Emulator &e : foundA5200) {
                add_a5200_emulator(m_a5200, e);
                names << QString::fromStdString(e.brand + (e.version.empty() ? "" : " " + e.version));
                vlog::line("Atari 5200", "emulator found: " + e.brand + " " + e.version + " -- " +
                                      e.exe.u8string());
            }
            if (!foundA5200.empty())
                saveA5200Settings();
            for (const A7800Emulator &e : foundA7800) {
                add_a7800_emulator(m_a7800, e);
                names << QString::fromStdString(e.brand + (e.version.empty() ? "" : " " + e.version));
                vlog::line("Atari 7800", "emulator found: " + e.brand + " " + e.version + " -- " +
                                      e.exe.u8string());
            }
            if (!foundA7800.empty())
                saveA7800Settings();
            for (const JaguarEmulator &e : foundJaguar) {
                add_jaguar_emulator(m_jaguar, e);
                names << QString::fromStdString(e.brand + (e.version.empty() ? "" : " " + e.version));
                vlog::line("Atari Jaguar", "emulator found: " + e.brand + " " + e.version + " -- " +
                                      e.exe.u8string());
            }
            if (!foundJaguar.empty())
                saveJaguarSettings();
            add_genesis_emulators(m_genesis, foundGenesis);
            for (const GenesisEmulator &e : foundGenesis) {
                names << QString::fromStdString(e.brand + (e.version.empty() ? "" : " " + e.version));
                vlog::line("Genesis", "emulator found: " + e.brand + " " + e.version + " -- " +
                                      e.exe.u8string());
            }
            if (!foundGenesis.empty())
                saveGenesisSettings();
            add_saturn_emulators(m_saturn, foundSaturn);
            for (const SaturnEmulator &e : foundSaturn) {
                names << QString::fromStdString(e.brand + (e.version.empty() ? "" : " " + e.version));
                vlog::line("Saturn", "emulator found: " + e.brand + " " + e.version + " -- " +
                                     e.exe.u8string());
            }
            if (!foundSaturn.empty())
                saveSaturnSettings();
            add_dreamcast_emulators(m_dreamcast, foundDreamcast);
            for (const DreamcastEmulator &e : foundDreamcast) {
                names << QString::fromStdString(e.brand + (e.version.empty() ? "" : " " + e.version));
                vlog::line("Dreamcast", "emulator found: " + e.brand + " " + e.version + " -- " +
                                     e.exe.u8string());
            }
            if (!foundDreamcast.empty())
                saveDreamcastSettings();
            add_cdi_emulators(m_cdi, foundCdi);
            for (const CdiEmulator &e : foundCdi) {
                names << QString::fromStdString(e.brand + (e.version.empty() ? "" : " " + e.version));
                vlog::line("CD-i", "emulator found: " + e.brand + " " + e.version + " -- " +
                                     e.exe.u8string());
            }
            if (!foundCdi.empty())
                saveCdiSettings();
            for (const SnesEmulator &e : foundSnes) {
                add_snes_emulator(m_snes, e);
                // Mesen is listed under the NES already.
                if (e.kind != SnesKind::Mesen)
                    names << QString::fromStdString(e.brand + (e.version.empty() ? "" : " " + e.version));
                vlog::line("SNES", "emulator found: " + e.brand + " " + e.version + " -- " +
                                       e.exe.u8string());
            }
            if (!foundSnes.empty())
                saveSnesSettings();
            for (const GbEmulator &e : foundGb) {
                add_gb_emulator(m_gb, e);
                // Mesen and RetroArch are listed under other consoles already.
                if (e.kind == GbKind::Mgba || e.kind == GbKind::SameBoy)
                    names << QString::fromStdString(e.brand + (e.version.empty() ? "" : " " + e.version));
                vlog::line("Game Boy", "emulator found: " + e.brand + " " + e.version + " -- " +
                                           e.exe.u8string());
            }
            if (!foundGb.empty())
                saveGbSettings();
            for (const GcEmulator &e : foundGc) {
                add_gc_emulator(m_gc, e);
                names << QString::fromStdString(e.brand + (e.version.empty() ? "" : " " + e.version));
                vlog::line("GameCube", "emulator found: " + e.brand + " " + e.version + " -- " +
                                           e.exe.u8string());
            }
            if (!foundGc.empty())
                saveGcSettings();
            // The same Dolphin, for Wii games: already named above.
            for (const WiiEmulator &e : foundWii) {
                add_wii_emulator(m_wii, e);
                vlog::line("Wii", "emulator found: " + e.brand + " " + e.version + " -- " +
                                      e.exe.u8string());
            }
            if (!foundWii.empty())
                saveWiiSettings();
            for (const XboxEmulator &e : foundXbox) {
                m_xbox.emulator = e;
                names << QString::fromStdString(e.brand + (e.version.empty() ? "" : " " + e.version));
                vlog::line("Xbox", "emulator found: " + e.brand + " " + e.version + " -- " +
                                       e.exe.u8string());
            }
            if (!foundXbox.empty())
                saveXboxSettings();
            for (const Xbox360Emulator &e : foundX360) {
                m_x360.emulator = e;
                names << QString::fromStdString(e.brand + (e.version.empty() ? "" : " " + e.version) +
                                                (e.manager.empty() ? "" : " (Xenia Manager)"));
                vlog::line("Xbox 360", "emulator found: " + e.brand + " " + e.version + " -- " +
                                           e.exe.u8string() +
                                           (e.manager.empty() ? std::string()
                                                              : ", via " + e.manager.u8string()));
            }
            if (!foundX360.empty())
                saveXbox360Settings();
            for (const Ps3Emulator &e : foundPs3) {
                m_ps3.emulator = e;
                names << QString::fromStdString(e.brand + (e.version.empty() ? "" : " " + e.version));
                vlog::line("PS3", "emulator found: " + e.brand + " " + e.version + " -- " +
                                      e.exe.u8string());
            }
            if (!foundPs3.empty())
                savePs3Settings();
            for (const Ps4Emulator &e : foundPs4) {
                m_ps4.emulator = e;
                names << QString::fromStdString(e.brand + (e.version.empty() ? "" : " " + e.version));
                vlog::line("PS4", "emulator found: " + e.brand + " " + e.version + " -- " +
                                      e.exe.u8string());
            }
            if (!foundPs4.empty())
                savePs4Settings();
            for (const PspEmulator &e : foundPsp) {
                add_psp_emulator(m_psp, e);
                names << QString::fromStdString(e.brand + (e.version.empty() ? "" : " " + e.version));
                vlog::line("PSP", "emulator found: " + e.brand + " " + e.version + " -- " +
                                      e.exe.u8string());
            }
            if (!foundPsp.empty())
                savePspSettings();
            for (const VitaEmulator &e : foundVita) {
                m_vita.emulator = e;
                names << QString::fromStdString(e.brand + (e.version.empty() ? "" : " " + e.version));
                vlog::line("PS Vita", "emulator found: " + e.brand + " " + e.version + " -- " +
                                          e.exe.u8string());
            }
            if (!foundVita.empty())
                saveVitaSettings();
            for (const WiiUEmulator &e : foundWiiU) {
                add_wiiu_emulator(m_wiiu, e);
                names << QString::fromStdString(e.brand + (e.version.empty() ? "" : " " + e.version));
                vlog::line("Wii U", "emulator found: " + e.brand + " " + e.version + " -- " +
                                        e.exe.u8string());
            }
            if (!foundWiiU.empty())
                saveWiiUSettings();
            const bool any = !found.empty() || !found3ds.empty() || !foundDs.empty() ||
                             !foundPs2.empty() || !foundPs1.empty() || !foundN64.empty() ||
                             !foundNes.empty() || !foundSnes.empty() || !foundA2600.empty() || !foundA5200.empty() || !foundA7800.empty() || !foundJaguar.empty() || !foundGenesis.empty() || !foundSaturn.empty() || !foundDreamcast.empty() || !foundCdi.empty() ||
                             !foundGb.empty() ||
                             !foundGc.empty() ||
                             !foundXbox.empty() || !foundX360.empty() || !foundPs3.empty() ||
                             !foundPs4.empty() ||
                             !foundPsp.empty() || !foundVita.empty() || !foundWiiU.empty();
            emit switchScanFinished(!any
                                        ? QStringLiteral("No emulators found in ") +
                                              QDir::toNativeSeparators(folder) + "."
                                        : QStringLiteral("Found ") + names.join(", ") +
                                              QString::fromUtf8(" \u2014 rescanning library\u2026"));
            // A portable emulator's config lists its own game folders.
            if (any)
                loadGames();
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
}

QString VortexBridge::addSwitchEmulator(QString exeUrl) {
    const QUrl url(exeUrl);
    const QString exe = url.isLocalFile() ? url.toLocalFile() : exeUrl;
    N3dsEmulator azahar;
    if (!exe.isEmpty() && identify_n3ds_emulator(fs::path(exe.toStdWString()), azahar)) {
        m_n3ds.emulator = azahar;
        vlog::line("3DS", "emulator added: " + azahar.brand + " " + azahar.version + " -- " +
                              azahar.exe.u8string());
        saveN3dsSettings();
        loadGames();
        return QString();
    }
    XboxEmulator xemu;
    if (!exe.isEmpty() && identify_xbox_emulator(fs::path(exe.toStdWString()), xemu)) {
        m_xbox.emulator = xemu;
        vlog::line("Xbox", "emulator added: " + xemu.brand + " " + xemu.version + " -- " +
                               xemu.exe.u8string());
        saveXboxSettings();
        loadGames();
        return QString();
    }
    Xbox360Emulator xenia;
    if (!exe.isEmpty() && identify_xbox360_emulator(fs::path(exe.toStdWString()), xenia)) {
        m_x360.emulator = xenia;
        vlog::line("Xbox 360", "emulator added: " + xenia.brand + " " + xenia.version + " -- " +
                                   xenia.exe.u8string() +
                                   (xenia.manager.empty() ? std::string()
                                                          : ", via " + xenia.manager.u8string()));
        saveXbox360Settings();
        loadGames();
        return QString();
    }
    Ps3Emulator rpcs3;
    if (!exe.isEmpty() && identify_ps3_emulator(fs::path(exe.toStdWString()), rpcs3)) {
        m_ps3.emulator = rpcs3;
        vlog::line("PS3", "emulator added: " + rpcs3.brand + " " + rpcs3.version + " -- " +
                              rpcs3.exe.u8string());
        savePs3Settings();
        loadGames();
        return QString();
    }
    Ps4Emulator shadps4;
    if (!exe.isEmpty() && identify_ps4_emulator(fs::path(exe.toStdWString()), shadps4)) {
        m_ps4.emulator = shadps4;
        vlog::line("PS4", "emulator added: " + shadps4.brand + " " + shadps4.version + " -- " +
                              shadps4.exe.u8string());
        savePs4Settings();
        loadGames();
        return QString();
    }
    VitaEmulator vita3k;
    if (!exe.isEmpty() && identify_vita_emulator(fs::path(exe.toStdWString()), vita3k)) {
        m_vita.emulator = vita3k;
        vlog::line("PS Vita", "emulator added: " + vita3k.brand + " " + vita3k.version + " -- " +
                                  vita3k.exe.u8string());
        saveVitaSettings();
        loadGames();
        return QString();
    }
    if (!exe.isEmpty()) {
        const fs::path path(exe.toStdWString());
        // One RetroArch can be a DS, PS1, PS2, PSP, N64, NES, SNES, Game Boy
        // and GameCube emulator at once, and one Mesen an NES, SNES and Game
        // Boy emulator.
        const std::vector<DsEmulator> ds = identify_ds_emulators(path);
        const std::vector<Ps2Emulator> ps2 = identify_ps2_emulators(path);
        const std::vector<Ps1Emulator> ps1 = identify_ps1_emulators(path);
        const std::vector<N64Emulator> n64 = identify_n64_emulators(path);
        const std::vector<NesEmulator> nes = identify_nes_emulators(path);
        const std::vector<SnesEmulator> snes = identify_snes_emulators(path);
        const std::vector<A2600Emulator> a2600 = identify_a2600_emulators(path);
        const std::vector<A5200Emulator> a5200 = identify_a5200_emulators(path);
        const std::vector<A7800Emulator> a7800 = identify_a7800_emulators(path);
        const std::vector<JaguarEmulator> jaguar = identify_jaguar_emulators(path);
        const std::vector<GenesisEmulator> genesis = identify_genesis_emulators(path);
        const std::vector<SaturnEmulator> saturn = identify_saturn_emulators(path);
        const std::vector<DreamcastEmulator> dreamcast = identify_dreamcast_emulators(path);
        const std::vector<CdiEmulator> cdi = identify_cdi_emulators(path);
        const std::vector<GbEmulator> gb = identify_gb_emulators(path);
        const std::vector<GcEmulator> gc = identify_gc_emulators(path);
        const std::vector<WiiEmulator> wii = identify_wii_emulators(path);
        const std::vector<WiiUEmulator> wiiu = identify_wiiu_emulators(path);
        const std::vector<PspEmulator> psp = identify_psp_emulators(path);
        if (ds.empty() && ps2.empty() && ps1.empty() && n64.empty() && nes.empty() &&
            snes.empty() && a2600.empty() && a5200.empty() && a7800.empty() && jaguar.empty() && genesis.empty() && saturn.empty() && dreamcast.empty() && cdi.empty() && gb.empty() && gc.empty() && psp.empty() &&
            is_retroarch_exe(path))
            return QStringLiteral("This RetroArch has no DS, PS1, PS2, PSP, N64, NES, SNES, Atari 2600, Atari 5200, Atari 7800, Atari Jaguar, Genesis, Saturn, Dreamcast, Philips CD-i, Game Boy or GameCube core. Install "
                                  "melonDS DS, melonDS or DeSmuME (DS), Beetle PSX HW, Beetle PSX, "
                                  "SwanStation or PCSX ReARMed (PS1), LRPS2 (PS2), PPSSPP (PSP), "
                                  "Mupen64Plus-Next or ParaLLEl N64 (N64), or Mesen, Nestopia, "
                                  "FCEUmm or QuickNES (NES), or Snes9x, bsnes, bsnes-hd beta "
                                  "or Mesen-S (SNES), or Stella (Atari 2600), or a5200 (Atari 5200), or ProSystem (Atari 7800), or Virtual Jaguar (Atari Jaguar), or Genesis Plus GX, PicoDrive or BlastEm (Genesis), or Beetle Saturn, YabaSanshiro, Yabause or Kronos (Saturn), or Flycast (Dreamcast), or SAME CDi or CDi 2015 (Philips CD-i), or mGBA or SameBoy (Game Boy, GBA), "
                                  "or Dolphin (GameCube) from its "
                                  "Online Updater, then add it again.");
        if (!ds.empty() || !ps2.empty() || !ps1.empty() || !n64.empty() || !nes.empty() ||
            !snes.empty() || !a2600.empty() || !a5200.empty() || !a7800.empty() || !jaguar.empty() || !genesis.empty() || !saturn.empty() || !dreamcast.empty() || !cdi.empty() || !gb.empty() || !gc.empty() || !wii.empty() || !wiiu.empty() ||
            !psp.empty()) {
            for (const DsEmulator &e : ds) {
                add_ds_emulator(m_ds, e);
                vlog::line("DS", "emulator added: " + e.brand + " " + e.version + " -- " +
                                     e.exe.u8string());
            }
            for (const Ps2Emulator &e : ps2) {
                add_ps2_emulator(m_ps2, e);
                vlog::line("PS2", "emulator added: " + e.brand + " " + e.version + " -- " +
                                      e.exe.u8string());
            }
            if (!ds.empty())
                saveDsSettings();
            for (const Ps1Emulator &e : ps1) {
                add_ps1_emulator(m_ps1, e);
                vlog::line("PS1", "emulator added: " + e.brand + " " + e.version + " -- " +
                                      e.exe.u8string());
            }
            if (!ps2.empty())
                savePs2Settings();
            if (!ps1.empty())
                savePs1Settings();
            for (const N64Emulator &e : n64) {
                add_n64_emulator(m_n64, e);
                vlog::line("N64", "emulator added: " + e.brand + " " + e.version + " -- " +
                                      e.exe.u8string());
            }
            if (!n64.empty())
                saveN64Settings();
            for (const NesEmulator &e : nes) {
                add_nes_emulator(m_nes, e);
                vlog::line("NES", "emulator added: " + e.brand + " " + e.version + " -- " +
                                      e.exe.u8string());
            }
            if (!nes.empty())
                saveNesSettings();
            for (const A2600Emulator &e : a2600) {
                add_a2600_emulator(m_a2600, e);
                vlog::line("Atari 2600", "emulator added: " + e.brand + " " + e.version + " -- " +
                                      e.exe.u8string());
            }
            if (!a2600.empty())
                saveA2600Settings();
            for (const A5200Emulator &e : a5200) {
                add_a5200_emulator(m_a5200, e);
                vlog::line("Atari 5200", "emulator added: " + e.brand + " " + e.version + " -- " +
                                      e.exe.u8string());
            }
            if (!a5200.empty())
                saveA5200Settings();
            for (const A7800Emulator &e : a7800) {
                add_a7800_emulator(m_a7800, e);
                vlog::line("Atari 7800", "emulator added: " + e.brand + " " + e.version + " -- " +
                                      e.exe.u8string());
            }
            if (!a7800.empty())
                saveA7800Settings();
            for (const JaguarEmulator &e : jaguar) {
                add_jaguar_emulator(m_jaguar, e);
                vlog::line("Atari Jaguar", "emulator added: " + e.brand + " " + e.version + " -- " +
                                      e.exe.u8string());
            }
            if (!jaguar.empty())
                saveJaguarSettings();
            add_genesis_emulators(m_genesis, genesis);
            for (const GenesisEmulator &e : genesis) {
                vlog::line("Genesis", "emulator added: " + e.brand + " " + e.version + " -- " +
                                      e.exe.u8string());
            }
            if (!genesis.empty())
                saveGenesisSettings();
            add_saturn_emulators(m_saturn, saturn);
            for (const SaturnEmulator &e : saturn) {
                vlog::line("Saturn", "emulator added: " + e.brand + " " + e.version + " -- " +
                                     e.exe.u8string());
            }
            if (!saturn.empty())
                saveSaturnSettings();
            add_dreamcast_emulators(m_dreamcast, dreamcast);
            for (const DreamcastEmulator &e : dreamcast) {
                vlog::line("Dreamcast", "emulator added: " + e.brand + " " + e.version + " -- " +
                                     e.exe.u8string());
            }
            if (!dreamcast.empty())
                saveDreamcastSettings();
            add_cdi_emulators(m_cdi, cdi);
            for (const CdiEmulator &e : cdi) {
                vlog::line("CD-i", "emulator added: " + e.brand + " " + e.version + " -- " +
                                     e.exe.u8string());
            }
            if (!cdi.empty())
                saveCdiSettings();
            for (const SnesEmulator &e : snes) {
                add_snes_emulator(m_snes, e);
                vlog::line("SNES", "emulator added: " + e.brand + " " + e.version + " -- " +
                                       e.exe.u8string());
            }
            if (!snes.empty())
                saveSnesSettings();
            for (const GbEmulator &e : gb) {
                add_gb_emulator(m_gb, e);
                vlog::line("Game Boy", "emulator added: " + e.brand + " " + e.version + " -- " +
                                           e.exe.u8string());
            }
            if (!gb.empty())
                saveGbSettings();
            for (const GcEmulator &e : gc) {
                add_gc_emulator(m_gc, e);
                vlog::line("GameCube", "emulator added: " + e.brand + " " + e.version + " -- " +
                                           e.exe.u8string());
            }
            if (!gc.empty())
                saveGcSettings();
            for (const WiiEmulator &e : wii) {
                add_wii_emulator(m_wii, e);
                vlog::line("Wii", "emulator added: " + e.brand + " " + e.version + " -- " +
                                      e.exe.u8string());
            }
            if (!wii.empty())
                saveWiiSettings();
            for (const WiiUEmulator &e : wiiu) {
                add_wiiu_emulator(m_wiiu, e);
                vlog::line("Wii U", "emulator added: " + e.brand + " " + e.version + " -- " +
                                        e.exe.u8string());
            }
            if (!wiiu.empty())
                saveWiiUSettings();
            for (const PspEmulator &e : psp) {
                add_psp_emulator(m_psp, e);
                vlog::line("PSP", "emulator added: " + e.brand + " " + e.version + " -- " +
                                      e.exe.u8string());
            }
            if (!psp.empty())
                savePspSettings();
            loadGames();
            return QString();
        }
    }
    SwitchEmulator e;
    if (exe.isEmpty() || !identify_switch_emulator(fs::path(exe.toStdWString()), e))
        return QStringLiteral("Not an emulator Vortex knows: pick eden.exe, yuzu.exe, "
                              "suyu.exe, sudachi.exe, citron.exe or Ryujinx.exe for Switch, "
                              "azahar.exe for 3DS, melonDS.exe, DeSmuME or retroarch.exe "
                              "for DS, duckstation-qt.exe or retroarch.exe for PS1, "
                              "pcsx2-qt.exe or retroarch.exe for PS2, gopher64 or "
                              "retroarch.exe for N64, Mesen.exe or retroarch.exe "
                              "for NES, snes9x.exe, bsnes.exe, Mesen.exe or "
                              "retroarch.exe for SNES, Stella.exe or retroarch.exe for Atari 2600, "
                              "Altirra64.exe or retroarch.exe for Atari 5200, "
                              "a7800.exe or retroarch.exe for Atari 7800, BigPEmu.exe or retroarch.exe for Atari Jaguar, blastem.exe, ares.exe, "
                              "Fusion.exe or retroarch.exe for Genesis, 32X and Sega CD, ymir-sdl3.exe, "
                              "yabasanshiro.exe, mednafen.exe or retroarch.exe for Saturn, flycast.exe or retroarch.exe for Dreamcast, opencdi.exe or retroarch.exe for Philips CD-i, mGBA.exe, sameboy.exe, Mesen.exe or "
                              "retroarch.exe for Game Boy and GBA, Dolphin.exe or retroarch.exe "
                              "for GameCube, Dolphin.exe for Wii, Cemu.exe for Wii U, xemu.exe for Xbox, XeniaManager.exe, "
                              "xenia_canary.exe or xenia.exe for Xbox 360, rpcs3.exe "
                              "for PS3, shadPS4QtLauncher.exe or shadPS4.exe for PS4, "
                              "PPSSPPWindows64.exe or retroarch.exe for PSP, "
                              "or Vita3K.exe for PS Vita.");
    add_switch_emulator(m_switch, e);
    vlog::line("Switch", "emulator added: " + e.brand + " " + e.version + " -- " + e.exe.u8string());
    saveSwitchSettings();
    loadGames();
    return QString();
}

void VortexBridge::removeSwitchEmulator(QString id) {
    const std::string key = id.toStdString();
    auto &list = m_switch.emulators;
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&](const SwitchEmulator &e) { return e.id == key; }),
               list.end());
    for (auto it = m_switch.perGame.begin(); it != m_switch.perGame.end();)
        it = it->second == key ? m_switch.perGame.erase(it) : std::next(it);
    if (m_switch.defaultId == key)
        m_switch.defaultId = list.empty() ? std::string() : list.front().id;
    saveSwitchSettings();
}

void VortexBridge::setDefaultSwitchEmulator(QString id) {
    if (!m_switch.find(id.toStdString()))
        return;
    m_switch.defaultId = id.toStdString();
    saveSwitchSettings();
}

static const BridgeGame *findSwitchGame(const std::vector<BridgeGame> &games,
                                        const QString &installDir) {
    for (const BridgeGame &bg : games)
        if (bg.source == "Switch"
            && QString::fromStdString(bg.installDir.u8string())
                       .compare(installDir, Qt::CaseInsensitive) == 0)
            return &bg;
    return nullptr;
}

void VortexBridge::setGameSwitchEmulator(QString installDir, QString id) {
    const BridgeGame *bg = findSwitchGame(m_internalGames, installDir);
    if (!bg)
        return;
    const std::string key = switch_game_key(bg->switchTitleId, bg->gamePath);
    if (id.isEmpty() || !m_switch.find(id.toStdString()))
        m_switch.perGame.erase(key);
    else
        m_switch.perGame[key] = id.toStdString();
    saveSwitchSettings();
}

QString VortexBridge::gameSwitchEmulator(QString installDir) const {
    const BridgeGame *bg = findSwitchGame(m_internalGames, installDir);
    if (!bg)
        return QString();
    const auto it = m_switch.perGame.find(switch_game_key(bg->switchTitleId, bg->gamePath));
    return it == m_switch.perGame.end() ? QString() : QString::fromStdString(it->second);
}

// ─────────────────────────────────────────────────────────────────────────────
// DS emulators and ROM folders -- the same page.
// ─────────────────────────────────────────────────────────────────────────────
QVariantList VortexBridge::dsEmulators() const {
    QVariantList list;
    const DsEmulator *def = m_ds.emulator_for(std::string());
    for (const DsEmulator &e : m_ds.emulators) {
        std::error_code ec;
        QVariantMap row;
        row["id"]        = QString::fromStdString(e.id);
        row["brand"]     = QString::fromStdString(e.brand);
        row["version"]   = QString::fromStdString(e.version);
        row["exe"]       = QString::fromStdString(e.exe.u8string());
        row["core"]      = QString::fromStdString(e.core.u8string());
        row["isDefault"] = def && def->id == e.id;
        row["missing"]   = !fs::exists(e.exe, ec)
                           || (e.kind == DsKind::RetroArch && !fs::exists(e.core, ec));
        list.append(row);
    }
    return list;
}

QVariantList VortexBridge::dsRomFolders() const {
    QVariantList list;
    for (const emu::RomDir &dir : ds_rom_dirs(m_ds)) {
        std::error_code ec;
        QVariantMap row;
        row["path"]    = QString::fromStdString(dir.path.u8string());
        row["from"]    = QString::fromStdString(dir.from);
        row["deep"]    = dir.deep;
        row["own"]     = dir.from == "Vortex";
        row["missing"] = !fs::is_directory(dir.path, ec);
        list.append(row);
    }
    return list;
}

void VortexBridge::saveDsSettings() {
    if (!save_ds_settings(m_ds))
        vlog::line("DS", "could not save ds_emulators.txt");
    emit dsEmulatorsChanged();
}

void VortexBridge::removeDsEmulator(QString id) {
    const std::string key = id.toStdString();
    auto &list = m_ds.emulators;
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&](const DsEmulator &e) { return e.id == key; }),
               list.end());
    for (auto it = m_ds.perGame.begin(); it != m_ds.perGame.end();)
        it = it->second == key ? m_ds.perGame.erase(it) : std::next(it);
    if (m_ds.defaultId == key)
        m_ds.defaultId = list.empty() ? std::string() : list.front().id;
    vlog::line("DS", "emulator removed: " + key);
    saveDsSettings();
}

void VortexBridge::setDefaultDsEmulator(QString id) {
    if (!m_ds.find(id.toStdString()))
        return;
    m_ds.defaultId = id.toStdString();
    saveDsSettings();
}

void VortexBridge::setGameDsEmulator(QString installDir, QString id) {
    const std::string key = ds_game_key(fs::path(installDir.toStdWString()));
    if (id.isEmpty() || !m_ds.find(id.toStdString()))
        m_ds.perGame.erase(key);
    else
        m_ds.perGame[key] = id.toStdString();
    saveDsSettings();
}

QString VortexBridge::gameDsEmulator(QString installDir) const {
    const auto it = m_ds.perGame.find(ds_game_key(fs::path(installDir.toStdWString())));
    return it == m_ds.perGame.end() ? QString() : QString::fromStdString(it->second);
}

void VortexBridge::addDsRomFolder(QString folderUrl) {
    const QUrl url(folderUrl);
    const QString folder = url.isLocalFile() ? url.toLocalFile() : folderUrl;
    if (folder.isEmpty())
        return;
    const fs::path dir = fs::path(folder.toStdWString()).make_preferred();
    for (const fs::path &have : m_ds.romFolders)
        if (QString::fromStdWString(have.wstring())
                .compare(QString::fromStdWString(dir.wstring()), Qt::CaseInsensitive) == 0)
            return;
    m_ds.romFolders.push_back(dir);
    vlog::line("DS", "ROM folder added: " + dir.u8string());
    saveDsSettings();
    loadGames();
}

void VortexBridge::removeDsRomFolder(QString folder) {
    auto &dirs = m_ds.romFolders;
    const auto before = dirs.size();
    dirs.erase(std::remove_if(dirs.begin(), dirs.end(),
                              [&](const fs::path &d) {
                                  return QString::fromStdWString(d.wstring())
                                             .compare(folder, Qt::CaseInsensitive) == 0;
                              }),
               dirs.end());
    if (dirs.size() == before)
        return;
    vlog::line("DS", "ROM folder removed: " + folder.toStdString());
    saveDsSettings();
    loadGames();
}

// ─────────────────────────────────────────────────────────────────────────────
// PS2 emulators and ROM folders -- the same page.
// ─────────────────────────────────────────────────────────────────────────────
QVariantList VortexBridge::ps2Emulators() const {
    QVariantList list;
    const Ps2Emulator *def = m_ps2.emulator_for(std::string());
    for (const Ps2Emulator &e : m_ps2.emulators) {
        std::error_code ec;
        QVariantMap row;
        row["id"]        = QString::fromStdString(e.id);
        row["brand"]     = QString::fromStdString(e.brand);
        row["version"]   = QString::fromStdString(e.version);
        row["exe"]       = QString::fromStdString(e.exe.u8string());
        row["core"]      = QString::fromStdString(e.core.u8string());
        row["isDefault"] = def && def->id == e.id;
        row["missing"]   = !fs::exists(e.exe, ec)
                           || (e.kind == Ps2Kind::RetroArch && !fs::exists(e.core, ec));
        list.append(row);
    }
    return list;
}

QVariantList VortexBridge::ps2RomFolders() const {
    QVariantList list;
    for (const emu::RomDir &dir : ps2_rom_dirs(m_ps2)) {
        std::error_code ec;
        QVariantMap row;
        row["path"]    = QString::fromStdString(dir.path.u8string());
        row["from"]    = QString::fromStdString(dir.from);
        row["deep"]    = dir.deep;
        row["own"]     = dir.from == "Vortex";
        row["missing"] = !fs::is_directory(dir.path, ec);
        list.append(row);
    }
    return list;
}

void VortexBridge::savePs2Settings() {
    if (!save_ps2_settings(m_ps2))
        vlog::line("PS2", "could not save ps2_emulators.txt");
    emit ps2EmulatorsChanged();
}

void VortexBridge::removePs2Emulator(QString id) {
    const std::string key = id.toStdString();
    auto &list = m_ps2.emulators;
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&](const Ps2Emulator &e) { return e.id == key; }),
               list.end());
    for (auto it = m_ps2.perGame.begin(); it != m_ps2.perGame.end();)
        it = it->second == key ? m_ps2.perGame.erase(it) : std::next(it);
    if (m_ps2.defaultId == key)
        m_ps2.defaultId = list.empty() ? std::string() : list.front().id;
    vlog::line("PS2", "emulator removed: " + key);
    savePs2Settings();
}

void VortexBridge::setDefaultPs2Emulator(QString id) {
    if (!m_ps2.find(id.toStdString()))
        return;
    m_ps2.defaultId = id.toStdString();
    savePs2Settings();
}

void VortexBridge::setGamePs2Emulator(QString installDir, QString id) {
    const std::string key = ps2_game_key(fs::path(installDir.toStdWString()));
    if (id.isEmpty() || !m_ps2.find(id.toStdString()))
        m_ps2.perGame.erase(key);
    else
        m_ps2.perGame[key] = id.toStdString();
    savePs2Settings();
}

QString VortexBridge::gamePs2Emulator(QString installDir) const {
    const auto it = m_ps2.perGame.find(ps2_game_key(fs::path(installDir.toStdWString())));
    return it == m_ps2.perGame.end() ? QString() : QString::fromStdString(it->second);
}

void VortexBridge::addPs2RomFolder(QString folderUrl) {
    const QUrl url(folderUrl);
    const QString folder = url.isLocalFile() ? url.toLocalFile() : folderUrl;
    if (folder.isEmpty())
        return;
    const fs::path dir = fs::path(folder.toStdWString()).make_preferred();
    for (const fs::path &have : m_ps2.romFolders)
        if (QString::fromStdWString(have.wstring())
                .compare(QString::fromStdWString(dir.wstring()), Qt::CaseInsensitive) == 0)
            return;
    m_ps2.romFolders.push_back(dir);
    vlog::line("PS2", "ROM folder added: " + dir.u8string());
    savePs2Settings();
    loadGames();
}

void VortexBridge::removePs2RomFolder(QString folder) {
    auto &dirs = m_ps2.romFolders;
    const auto before = dirs.size();
    dirs.erase(std::remove_if(dirs.begin(), dirs.end(),
                              [&](const fs::path &d) {
                                  return QString::fromStdWString(d.wstring())
                                             .compare(folder, Qt::CaseInsensitive) == 0;
                              }),
               dirs.end());
    if (dirs.size() == before)
        return;
    vlog::line("PS2", "ROM folder removed: " + folder.toStdString());
    savePs2Settings();
    loadGames();
}

// ─────────────────────────────────────────────────────────────────────────────
// PS1 emulators and ROM folders -- the same page.
// ─────────────────────────────────────────────────────────────────────────────
QVariantList VortexBridge::ps1Emulators() const {
    QVariantList list;
    const Ps1Emulator *def = m_ps1.emulator_for(std::string());
    for (const Ps1Emulator &e : m_ps1.emulators) {
        std::error_code ec;
        QVariantMap row;
        row["id"]        = QString::fromStdString(e.id);
        row["brand"]     = QString::fromStdString(e.brand);
        row["version"]   = QString::fromStdString(e.version);
        row["exe"]       = QString::fromStdString(e.exe.u8string());
        row["core"]      = QString::fromStdString(e.core.u8string());
        row["isDefault"] = def && def->id == e.id;
        row["missing"]   = !fs::exists(e.exe, ec)
                           || (e.kind == Ps1Kind::RetroArch && !fs::exists(e.core, ec));
        list.append(row);
    }
    return list;
}

QVariantList VortexBridge::ps1RomFolders() const {
    QVariantList list;
    for (const emu::RomDir &dir : ps1_rom_dirs(m_ps1)) {
        std::error_code ec;
        QVariantMap row;
        row["path"]    = QString::fromStdString(dir.path.u8string());
        row["from"]    = QString::fromStdString(dir.from);
        row["deep"]    = dir.deep;
        row["own"]     = dir.from == "Vortex";
        row["missing"] = !fs::is_directory(dir.path, ec);
        list.append(row);
    }
    return list;
}

void VortexBridge::savePs1Settings() {
    if (!save_ps1_settings(m_ps1))
        vlog::line("PS1", "could not save ps1_emulators.txt");
    emit ps1EmulatorsChanged();
}

void VortexBridge::removePs1Emulator(QString id) {
    const std::string key = id.toStdString();
    auto &list = m_ps1.emulators;
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&](const Ps1Emulator &e) { return e.id == key; }),
               list.end());
    for (auto it = m_ps1.perGame.begin(); it != m_ps1.perGame.end();)
        it = it->second == key ? m_ps1.perGame.erase(it) : std::next(it);
    if (m_ps1.defaultId == key)
        m_ps1.defaultId = list.empty() ? std::string() : list.front().id;
    vlog::line("PS1", "emulator removed: " + key);
    savePs1Settings();
}

void VortexBridge::setDefaultPs1Emulator(QString id) {
    if (!m_ps1.find(id.toStdString()))
        return;
    m_ps1.defaultId = id.toStdString();
    savePs1Settings();
}

void VortexBridge::setGamePs1Emulator(QString installDir, QString id) {
    const std::string key = ps1_game_key(fs::path(installDir.toStdWString()));
    if (id.isEmpty() || !m_ps1.find(id.toStdString()))
        m_ps1.perGame.erase(key);
    else
        m_ps1.perGame[key] = id.toStdString();
    savePs1Settings();
}

QString VortexBridge::gamePs1Emulator(QString installDir) const {
    const auto it = m_ps1.perGame.find(ps1_game_key(fs::path(installDir.toStdWString())));
    return it == m_ps1.perGame.end() ? QString() : QString::fromStdString(it->second);
}

void VortexBridge::addPs1RomFolder(QString folderUrl) {
    const QUrl url(folderUrl);
    const QString folder = url.isLocalFile() ? url.toLocalFile() : folderUrl;
    if (folder.isEmpty())
        return;
    const fs::path dir = fs::path(folder.toStdWString()).make_preferred();
    for (const fs::path &have : m_ps1.romFolders)
        if (QString::fromStdWString(have.wstring())
                .compare(QString::fromStdWString(dir.wstring()), Qt::CaseInsensitive) == 0)
            return;
    m_ps1.romFolders.push_back(dir);
    vlog::line("PS1", "ROM folder added: " + dir.u8string());
    savePs1Settings();
    loadGames();
}

void VortexBridge::removePs1RomFolder(QString folder) {
    auto &dirs = m_ps1.romFolders;
    const auto before = dirs.size();
    dirs.erase(std::remove_if(dirs.begin(), dirs.end(),
                              [&](const fs::path &d) {
                                  return QString::fromStdWString(d.wstring())
                                             .compare(folder, Qt::CaseInsensitive) == 0;
                              }),
               dirs.end());
    if (dirs.size() == before)
        return;
    vlog::line("PS1", "ROM folder removed: " + folder.toStdString());
    savePs1Settings();
    loadGames();
}

// ─────────────────────────────────────────────────────────────────────────────
// PSP emulators and ROM folders -- the same page, as for PS1.
// ─────────────────────────────────────────────────────────────────────────────
QVariantList VortexBridge::pspEmulators() const {
    QVariantList list;
    const PspEmulator *def = m_psp.emulator_for(std::string());
    for (const PspEmulator &e : m_psp.emulators) {
        std::error_code ec;
        QVariantMap row;
        row["id"]        = QString::fromStdString(e.id);
        row["brand"]     = QString::fromStdString(e.brand);
        row["version"]   = QString::fromStdString(e.version);
        row["exe"]       = QString::fromStdString(e.exe.u8string());
        row["core"]      = QString::fromStdString(e.core.u8string());
        row["isDefault"] = def && def->id == e.id;
        row["missing"]   = !fs::exists(e.exe, ec)
                           || (e.kind == PspKind::RetroArch && !fs::exists(e.core, ec));
        list.append(row);
    }
    return list;
}

QVariantList VortexBridge::pspRomFolders() const {
    QVariantList list;
    for (const emu::RomDir &dir : psp_rom_dirs(m_psp)) {
        std::error_code ec;
        QVariantMap row;
        row["path"]    = QString::fromStdString(dir.path.u8string());
        row["from"]    = QString::fromStdString(dir.from);
        row["deep"]    = dir.deep;
        row["own"]     = dir.from == "Vortex";
        row["missing"] = !fs::is_directory(dir.path, ec);
        list.append(row);
    }
    return list;
}

void VortexBridge::savePspSettings() {
    if (!save_psp_settings(m_psp))
        vlog::line("PSP", "could not save psp_emulators.txt");
    emit pspEmulatorsChanged();
}

void VortexBridge::removePspEmulator(QString id) {
    const std::string key = id.toStdString();
    auto &list = m_psp.emulators;
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&](const PspEmulator &e) { return e.id == key; }),
               list.end());
    for (auto it = m_psp.perGame.begin(); it != m_psp.perGame.end();)
        it = it->second == key ? m_psp.perGame.erase(it) : std::next(it);
    if (m_psp.defaultId == key)
        m_psp.defaultId = list.empty() ? std::string() : list.front().id;
    vlog::line("PSP", "emulator removed: " + key);
    savePspSettings();
}

void VortexBridge::setDefaultPspEmulator(QString id) {
    if (!m_psp.find(id.toStdString()))
        return;
    m_psp.defaultId = id.toStdString();
    savePspSettings();
}

void VortexBridge::setGamePspEmulator(QString installDir, QString id) {
    const std::string key = psp_game_key(fs::path(installDir.toStdWString()));
    if (id.isEmpty() || !m_psp.find(id.toStdString()))
        m_psp.perGame.erase(key);
    else
        m_psp.perGame[key] = id.toStdString();
    savePspSettings();
}

QString VortexBridge::gamePspEmulator(QString installDir) const {
    const auto it = m_psp.perGame.find(psp_game_key(fs::path(installDir.toStdWString())));
    return it == m_psp.perGame.end() ? QString() : QString::fromStdString(it->second);
}

void VortexBridge::addPspRomFolder(QString folderUrl) {
    const QUrl url(folderUrl);
    const QString folder = url.isLocalFile() ? url.toLocalFile() : folderUrl;
    if (folder.isEmpty())
        return;
    const fs::path dir = fs::path(folder.toStdWString()).make_preferred();
    for (const fs::path &have : m_psp.romFolders)
        if (QString::fromStdWString(have.wstring())
                .compare(QString::fromStdWString(dir.wstring()), Qt::CaseInsensitive) == 0)
            return;
    m_psp.romFolders.push_back(dir);
    vlog::line("PSP", "ROM folder added: " + dir.u8string());
    savePspSettings();
    loadGames();
}

void VortexBridge::removePspRomFolder(QString folder) {
    auto &dirs = m_psp.romFolders;
    const auto before = dirs.size();
    dirs.erase(std::remove_if(dirs.begin(), dirs.end(),
                              [&](const fs::path &d) {
                                  return QString::fromStdWString(d.wstring())
                                             .compare(folder, Qt::CaseInsensitive) == 0;
                              }),
               dirs.end());
    if (dirs.size() == before)
        return;
    vlog::line("PSP", "ROM folder removed: " + folder.toStdString());
    savePspSettings();
    loadGames();
}

// ─────────────────────────────────────────────────────────────────────────────
// N64 emulators and ROM folders -- the same page.
// ─────────────────────────────────────────────────────────────────────────────
QVariantList VortexBridge::n64Emulators() const {
    QVariantList list;
    const N64Emulator *def = m_n64.emulator_for(std::string());
    for (const N64Emulator &e : m_n64.emulators) {
        std::error_code ec;
        QVariantMap row;
        row["id"]        = QString::fromStdString(e.id);
        row["brand"]     = QString::fromStdString(e.brand);
        row["version"]   = QString::fromStdString(e.version);
        row["exe"]       = QString::fromStdString(e.exe.u8string());
        row["core"]      = QString::fromStdString(e.core.u8string());
        row["isDefault"] = def && def->id == e.id;
        row["missing"]   = !fs::exists(e.exe, ec)
                           || (e.kind == N64Kind::RetroArch && !fs::exists(e.core, ec));
        list.append(row);
    }
    return list;
}

QVariantList VortexBridge::n64RomFolders() const {
    QVariantList list;
    for (const emu::RomDir &dir : n64_rom_dirs(m_n64)) {
        std::error_code ec;
        QVariantMap row;
        row["path"]    = QString::fromStdString(dir.path.u8string());
        row["from"]    = QString::fromStdString(dir.from);
        row["deep"]    = dir.deep;
        row["own"]     = dir.from == "Vortex";
        row["missing"] = !fs::is_directory(dir.path, ec);
        list.append(row);
    }
    return list;
}

void VortexBridge::saveN64Settings() {
    if (!save_n64_settings(m_n64))
        vlog::line("N64", "could not save n64_emulators.txt");
    emit n64EmulatorsChanged();
}

void VortexBridge::removeN64Emulator(QString id) {
    const std::string key = id.toStdString();
    auto &list = m_n64.emulators;
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&](const N64Emulator &e) { return e.id == key; }),
               list.end());
    for (auto it = m_n64.perGame.begin(); it != m_n64.perGame.end();)
        it = it->second == key ? m_n64.perGame.erase(it) : std::next(it);
    if (m_n64.defaultId == key)
        m_n64.defaultId = list.empty() ? std::string() : list.front().id;
    vlog::line("N64", "emulator removed: " + key);
    saveN64Settings();
}

void VortexBridge::setDefaultN64Emulator(QString id) {
    if (!m_n64.find(id.toStdString()))
        return;
    m_n64.defaultId = id.toStdString();
    saveN64Settings();
}

void VortexBridge::setGameN64Emulator(QString installDir, QString id) {
    const std::string key = n64_game_key(fs::path(installDir.toStdWString()));
    if (id.isEmpty() || !m_n64.find(id.toStdString()))
        m_n64.perGame.erase(key);
    else
        m_n64.perGame[key] = id.toStdString();
    saveN64Settings();
}

QString VortexBridge::gameN64Emulator(QString installDir) const {
    const auto it = m_n64.perGame.find(n64_game_key(fs::path(installDir.toStdWString())));
    return it == m_n64.perGame.end() ? QString() : QString::fromStdString(it->second);
}

void VortexBridge::addN64RomFolder(QString folderUrl) {
    const QUrl url(folderUrl);
    const QString folder = url.isLocalFile() ? url.toLocalFile() : folderUrl;
    if (folder.isEmpty())
        return;
    const fs::path dir = fs::path(folder.toStdWString()).make_preferred();
    for (const fs::path &have : m_n64.romFolders)
        if (QString::fromStdWString(have.wstring())
                .compare(QString::fromStdWString(dir.wstring()), Qt::CaseInsensitive) == 0)
            return;
    m_n64.romFolders.push_back(dir);
    vlog::line("N64", "ROM folder added: " + dir.u8string());
    saveN64Settings();
    loadGames();
}

void VortexBridge::removeN64RomFolder(QString folder) {
    auto &dirs = m_n64.romFolders;
    const auto before = dirs.size();
    dirs.erase(std::remove_if(dirs.begin(), dirs.end(),
                              [&](const fs::path &d) {
                                  return QString::fromStdWString(d.wstring())
                                             .compare(folder, Qt::CaseInsensitive) == 0;
                              }),
               dirs.end());
    if (dirs.size() == before)
        return;
    vlog::line("N64", "ROM folder removed: " + folder.toStdString());
    saveN64Settings();
    loadGames();
}

// ─────────────────────────────────────────────────────────────────────────────
// NES emulators and ROM folders -- the same page.
// ─────────────────────────────────────────────────────────────────────────────
QVariantList VortexBridge::nesEmulators() const {
    QVariantList list;
    const NesEmulator *def = m_nes.emulator_for(std::string());
    for (const NesEmulator &e : m_nes.emulators) {
        std::error_code ec;
        QVariantMap row;
        row["id"]        = QString::fromStdString(e.id);
        row["brand"]     = QString::fromStdString(e.brand);
        row["version"]   = QString::fromStdString(e.version);
        row["exe"]       = QString::fromStdString(e.exe.u8string());
        row["core"]      = QString::fromStdString(e.core.u8string());
        row["isDefault"] = def && def->id == e.id;
        row["missing"]   = !fs::exists(e.exe, ec)
                           || (e.kind == NesKind::RetroArch && !fs::exists(e.core, ec));
        list.append(row);
    }
    return list;
}

QVariantList VortexBridge::nesRomFolders() const {
    QVariantList list;
    for (const emu::RomDir &dir : nes_rom_dirs(m_nes)) {
        std::error_code ec;
        QVariantMap row;
        row["path"]    = QString::fromStdString(dir.path.u8string());
        row["from"]    = QString::fromStdString(dir.from);
        row["deep"]    = dir.deep;
        row["own"]     = dir.from == "Vortex";
        row["missing"] = !fs::is_directory(dir.path, ec);
        list.append(row);
    }
    return list;
}

void VortexBridge::saveNesSettings() {
    if (!save_nes_settings(m_nes))
        vlog::line("NES", "could not save nes_emulators.txt");
    emit nesEmulatorsChanged();
}

void VortexBridge::removeNesEmulator(QString id) {
    const std::string key = id.toStdString();
    auto &list = m_nes.emulators;
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&](const NesEmulator &e) { return e.id == key; }),
               list.end());
    for (auto it = m_nes.perGame.begin(); it != m_nes.perGame.end();)
        it = it->second == key ? m_nes.perGame.erase(it) : std::next(it);
    if (m_nes.defaultId == key)
        m_nes.defaultId = list.empty() ? std::string() : list.front().id;
    vlog::line("NES", "emulator removed: " + key);
    saveNesSettings();
}

void VortexBridge::setDefaultNesEmulator(QString id) {
    if (!m_nes.find(id.toStdString()))
        return;
    m_nes.defaultId = id.toStdString();
    saveNesSettings();
}

void VortexBridge::setGameNesEmulator(QString installDir, QString id) {
    const std::string key = nes_game_key(fs::path(installDir.toStdWString()));
    if (id.isEmpty() || !m_nes.find(id.toStdString()))
        m_nes.perGame.erase(key);
    else
        m_nes.perGame[key] = id.toStdString();
    saveNesSettings();
}

QString VortexBridge::gameNesEmulator(QString installDir) const {
    const auto it = m_nes.perGame.find(nes_game_key(fs::path(installDir.toStdWString())));
    return it == m_nes.perGame.end() ? QString() : QString::fromStdString(it->second);
}

void VortexBridge::addNesRomFolder(QString folderUrl) {
    const QUrl url(folderUrl);
    const QString folder = url.isLocalFile() ? url.toLocalFile() : folderUrl;
    if (folder.isEmpty())
        return;
    const fs::path dir = fs::path(folder.toStdWString()).make_preferred();
    for (const fs::path &have : m_nes.romFolders)
        if (QString::fromStdWString(have.wstring())
                .compare(QString::fromStdWString(dir.wstring()), Qt::CaseInsensitive) == 0)
            return;
    m_nes.romFolders.push_back(dir);
    vlog::line("NES", "ROM folder added: " + dir.u8string());
    saveNesSettings();
    loadGames();
}

void VortexBridge::removeNesRomFolder(QString folder) {
    auto &dirs = m_nes.romFolders;
    const auto before = dirs.size();
    dirs.erase(std::remove_if(dirs.begin(), dirs.end(),
                              [&](const fs::path &d) {
                                  return QString::fromStdWString(d.wstring())
                                             .compare(folder, Qt::CaseInsensitive) == 0;
                              }),
               dirs.end());
    if (dirs.size() == before)
        return;
    vlog::line("NES", "ROM folder removed: " + folder.toStdString());
    saveNesSettings();
    loadGames();
}

// ─────────────────────────────────────────────────────────────────────────────
// Atari 2600 emulators and ROM folders -- the same page.
// ─────────────────────────────────────────────────────────────────────────────
QVariantList VortexBridge::a2600Emulators() const {
    QVariantList list;
    const A2600Emulator *def = m_a2600.emulator_for(std::string());
    for (const A2600Emulator &e : m_a2600.emulators) {
        std::error_code ec;
        QVariantMap row;
        row["id"]        = QString::fromStdString(e.id);
        row["brand"]     = QString::fromStdString(e.brand);
        row["version"]   = QString::fromStdString(e.version);
        row["exe"]       = QString::fromStdString(e.exe.u8string());
        row["core"]      = QString::fromStdString(e.core.u8string());
        row["isDefault"] = def && def->id == e.id;
        row["missing"]   = !fs::exists(e.exe, ec)
                           || (e.kind == A2600Kind::RetroArch && !fs::exists(e.core, ec));
        list.append(row);
    }
    return list;
}

QVariantList VortexBridge::a2600RomFolders() const {
    QVariantList list;
    for (const emu::RomDir &dir : a2600_rom_dirs(m_a2600)) {
        std::error_code ec;
        QVariantMap row;
        row["path"]    = QString::fromStdString(dir.path.u8string());
        row["from"]    = QString::fromStdString(dir.from);
        row["deep"]    = dir.deep;
        row["own"]     = dir.from == "Vortex";
        row["missing"] = !fs::is_directory(dir.path, ec);
        list.append(row);
    }
    return list;
}

void VortexBridge::saveA2600Settings() {
    if (!save_a2600_settings(m_a2600))
        vlog::line("Atari 2600", "could not save atari2600_emulators.txt");
    emit a2600EmulatorsChanged();
}

void VortexBridge::removeA2600Emulator(QString id) {
    const std::string key = id.toStdString();
    auto &list = m_a2600.emulators;
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&](const A2600Emulator &e) { return e.id == key; }),
               list.end());
    for (auto it = m_a2600.perGame.begin(); it != m_a2600.perGame.end();)
        it = it->second == key ? m_a2600.perGame.erase(it) : std::next(it);
    if (m_a2600.defaultId == key)
        m_a2600.defaultId = list.empty() ? std::string() : list.front().id;
    vlog::line("Atari 2600", "emulator removed: " + key);
    saveA2600Settings();
}

void VortexBridge::setDefaultA2600Emulator(QString id) {
    if (!m_a2600.find(id.toStdString()))
        return;
    m_a2600.defaultId = id.toStdString();
    saveA2600Settings();
}

void VortexBridge::setGameA2600Emulator(QString installDir, QString id) {
    const std::string key = a2600_game_key(fs::path(installDir.toStdWString()));
    if (id.isEmpty() || !m_a2600.find(id.toStdString()))
        m_a2600.perGame.erase(key);
    else
        m_a2600.perGame[key] = id.toStdString();
    saveA2600Settings();
}

QString VortexBridge::gameA2600Emulator(QString installDir) const {
    const auto it = m_a2600.perGame.find(a2600_game_key(fs::path(installDir.toStdWString())));
    return it == m_a2600.perGame.end() ? QString() : QString::fromStdString(it->second);
}

void VortexBridge::addA2600RomFolder(QString folderUrl) {
    const QUrl url(folderUrl);
    const QString folder = url.isLocalFile() ? url.toLocalFile() : folderUrl;
    if (folder.isEmpty())
        return;
    const fs::path dir = fs::path(folder.toStdWString()).make_preferred();
    for (const fs::path &have : m_a2600.romFolders)
        if (QString::fromStdWString(have.wstring())
                .compare(QString::fromStdWString(dir.wstring()), Qt::CaseInsensitive) == 0)
            return;
    m_a2600.romFolders.push_back(dir);
    vlog::line("Atari 2600", "ROM folder added: " + dir.u8string());
    saveA2600Settings();
    loadGames();
}

void VortexBridge::removeA2600RomFolder(QString folder) {
    auto &dirs = m_a2600.romFolders;
    const auto before = dirs.size();
    dirs.erase(std::remove_if(dirs.begin(), dirs.end(),
                              [&](const fs::path &d) {
                                  return QString::fromStdWString(d.wstring())
                                             .compare(folder, Qt::CaseInsensitive) == 0;
                              }),
               dirs.end());
    if (dirs.size() == before)
        return;
    vlog::line("Atari 2600", "ROM folder removed: " + folder.toStdString());
    saveA2600Settings();
    loadGames();
}

// ─────────────────────────────────────────────────────────────────────────────
// Atari 5200 emulators and ROM folders -- the same page.
// ─────────────────────────────────────────────────────────────────────────────
QVariantList VortexBridge::a5200Emulators() const {
    QVariantList list;
    const A5200Emulator *def = m_a5200.emulator_for(std::string());
    for (const A5200Emulator &e : m_a5200.emulators) {
        std::error_code ec;
        QVariantMap row;
        row["id"]        = QString::fromStdString(e.id);
        row["brand"]     = QString::fromStdString(e.brand);
        row["version"]   = QString::fromStdString(e.version);
        row["exe"]       = QString::fromStdString(e.exe.u8string());
        row["core"]      = QString::fromStdString(e.core.u8string());
        row["isDefault"] = def && def->id == e.id;
        row["missing"]   = !fs::exists(e.exe, ec)
                           || (e.kind == A5200Kind::RetroArch && !fs::exists(e.core, ec));
        list.append(row);
    }
    return list;
}

QVariantList VortexBridge::a5200RomFolders() const {
    QVariantList list;
    for (const emu::RomDir &dir : a5200_rom_dirs(m_a5200)) {
        std::error_code ec;
        QVariantMap row;
        row["path"]    = QString::fromStdString(dir.path.u8string());
        row["from"]    = QString::fromStdString(dir.from);
        row["deep"]    = dir.deep;
        row["own"]     = dir.from == "Vortex";
        row["missing"] = !fs::is_directory(dir.path, ec);
        list.append(row);
    }
    return list;
}

void VortexBridge::saveA5200Settings() {
    if (!save_a5200_settings(m_a5200))
        vlog::line("Atari 5200", "could not save atari5200_emulators.txt");
    emit a5200EmulatorsChanged();
}

void VortexBridge::removeA5200Emulator(QString id) {
    const std::string key = id.toStdString();
    auto &list = m_a5200.emulators;
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&](const A5200Emulator &e) { return e.id == key; }),
               list.end());
    for (auto it = m_a5200.perGame.begin(); it != m_a5200.perGame.end();)
        it = it->second == key ? m_a5200.perGame.erase(it) : std::next(it);
    if (m_a5200.defaultId == key)
        m_a5200.defaultId = list.empty() ? std::string() : list.front().id;
    vlog::line("Atari 5200", "emulator removed: " + key);
    saveA5200Settings();
}

void VortexBridge::setDefaultA5200Emulator(QString id) {
    if (!m_a5200.find(id.toStdString()))
        return;
    m_a5200.defaultId = id.toStdString();
    saveA5200Settings();
}

void VortexBridge::setGameA5200Emulator(QString installDir, QString id) {
    const std::string key = a5200_game_key(fs::path(installDir.toStdWString()));
    if (id.isEmpty() || !m_a5200.find(id.toStdString()))
        m_a5200.perGame.erase(key);
    else
        m_a5200.perGame[key] = id.toStdString();
    saveA5200Settings();
}

QString VortexBridge::gameA5200Emulator(QString installDir) const {
    const auto it = m_a5200.perGame.find(a5200_game_key(fs::path(installDir.toStdWString())));
    return it == m_a5200.perGame.end() ? QString() : QString::fromStdString(it->second);
}

void VortexBridge::addA5200RomFolder(QString folderUrl) {
    const QUrl url(folderUrl);
    const QString folder = url.isLocalFile() ? url.toLocalFile() : folderUrl;
    if (folder.isEmpty())
        return;
    const fs::path dir = fs::path(folder.toStdWString()).make_preferred();
    for (const fs::path &have : m_a5200.romFolders)
        if (QString::fromStdWString(have.wstring())
                .compare(QString::fromStdWString(dir.wstring()), Qt::CaseInsensitive) == 0)
            return;
    m_a5200.romFolders.push_back(dir);
    vlog::line("Atari 5200", "ROM folder added: " + dir.u8string());
    saveA5200Settings();
    loadGames();
}

void VortexBridge::removeA5200RomFolder(QString folder) {
    auto &dirs = m_a5200.romFolders;
    const auto before = dirs.size();
    dirs.erase(std::remove_if(dirs.begin(), dirs.end(),
                              [&](const fs::path &d) {
                                  return QString::fromStdWString(d.wstring())
                                             .compare(folder, Qt::CaseInsensitive) == 0;
                              }),
               dirs.end());
    if (dirs.size() == before)
        return;
    vlog::line("Atari 5200", "ROM folder removed: " + folder.toStdString());
    saveA5200Settings();
    loadGames();
}

// ─────────────────────────────────────────────────────────────────────────────
// Atari 7800 emulators and ROM folders -- the same page.
// ─────────────────────────────────────────────────────────────────────────────
QVariantList VortexBridge::a7800Emulators() const {
    QVariantList list;
    const A7800Emulator *def = m_a7800.emulator_for(std::string());
    for (const A7800Emulator &e : m_a7800.emulators) {
        std::error_code ec;
        QVariantMap row;
        row["id"]        = QString::fromStdString(e.id);
        row["brand"]     = QString::fromStdString(e.brand);
        row["version"]   = QString::fromStdString(e.version);
        row["exe"]       = QString::fromStdString(e.exe.u8string());
        row["core"]      = QString::fromStdString(e.core.u8string());
        row["isDefault"] = def && def->id == e.id;
        row["missing"]   = !fs::exists(e.exe, ec)
                           || (e.kind == A7800Kind::RetroArch && !fs::exists(e.core, ec));
        list.append(row);
    }
    return list;
}

QVariantList VortexBridge::a7800RomFolders() const {
    QVariantList list;
    for (const emu::RomDir &dir : a7800_rom_dirs(m_a7800)) {
        std::error_code ec;
        QVariantMap row;
        row["path"]    = QString::fromStdString(dir.path.u8string());
        row["from"]    = QString::fromStdString(dir.from);
        row["deep"]    = dir.deep;
        row["own"]     = dir.from == "Vortex";
        row["missing"] = !fs::is_directory(dir.path, ec);
        list.append(row);
    }
    return list;
}

void VortexBridge::saveA7800Settings() {
    if (!save_a7800_settings(m_a7800))
        vlog::line("Atari 7800", "could not save atari7800_emulators.txt");
    emit a7800EmulatorsChanged();
}

void VortexBridge::removeA7800Emulator(QString id) {
    const std::string key = id.toStdString();
    auto &list = m_a7800.emulators;
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&](const A7800Emulator &e) { return e.id == key; }),
               list.end());
    for (auto it = m_a7800.perGame.begin(); it != m_a7800.perGame.end();)
        it = it->second == key ? m_a7800.perGame.erase(it) : std::next(it);
    if (m_a7800.defaultId == key)
        m_a7800.defaultId = list.empty() ? std::string() : list.front().id;
    vlog::line("Atari 7800", "emulator removed: " + key);
    saveA7800Settings();
}

void VortexBridge::setDefaultA7800Emulator(QString id) {
    if (!m_a7800.find(id.toStdString()))
        return;
    m_a7800.defaultId = id.toStdString();
    saveA7800Settings();
}

void VortexBridge::setGameA7800Emulator(QString installDir, QString id) {
    const std::string key = a7800_game_key(fs::path(installDir.toStdWString()));
    if (id.isEmpty() || !m_a7800.find(id.toStdString()))
        m_a7800.perGame.erase(key);
    else
        m_a7800.perGame[key] = id.toStdString();
    saveA7800Settings();
}

QString VortexBridge::gameA7800Emulator(QString installDir) const {
    const auto it = m_a7800.perGame.find(a7800_game_key(fs::path(installDir.toStdWString())));
    return it == m_a7800.perGame.end() ? QString() : QString::fromStdString(it->second);
}

void VortexBridge::addA7800RomFolder(QString folderUrl) {
    const QUrl url(folderUrl);
    const QString folder = url.isLocalFile() ? url.toLocalFile() : folderUrl;
    if (folder.isEmpty())
        return;
    const fs::path dir = fs::path(folder.toStdWString()).make_preferred();
    for (const fs::path &have : m_a7800.romFolders)
        if (QString::fromStdWString(have.wstring())
                .compare(QString::fromStdWString(dir.wstring()), Qt::CaseInsensitive) == 0)
            return;
    m_a7800.romFolders.push_back(dir);
    vlog::line("Atari 7800", "ROM folder added: " + dir.u8string());
    saveA7800Settings();
    loadGames();
}

void VortexBridge::removeA7800RomFolder(QString folder) {
    auto &dirs = m_a7800.romFolders;
    const auto before = dirs.size();
    dirs.erase(std::remove_if(dirs.begin(), dirs.end(),
                              [&](const fs::path &d) {
                                  return QString::fromStdWString(d.wstring())
                                             .compare(folder, Qt::CaseInsensitive) == 0;
                              }),
               dirs.end());
    if (dirs.size() == before)
        return;
    vlog::line("Atari 7800", "ROM folder removed: " + folder.toStdString());
    saveA7800Settings();
    loadGames();
}

// ─────────────────────────────────────────────────────────────────────────────
// Atari Jaguar emulators and ROM folders -- the same page.
// ─────────────────────────────────────────────────────────────────────────────
QVariantList VortexBridge::jaguarEmulators() const {
    QVariantList list;
    const JaguarEmulator *def = m_jaguar.emulator_for(std::string());
    for (const JaguarEmulator &e : m_jaguar.emulators) {
        std::error_code ec;
        QVariantMap row;
        row["id"]        = QString::fromStdString(e.id);
        row["brand"]     = QString::fromStdString(e.brand);
        row["version"]   = QString::fromStdString(e.version);
        row["exe"]       = QString::fromStdString(e.exe.u8string());
        row["core"]      = QString::fromStdString(e.core.u8string());
        row["isDefault"] = def && def->id == e.id;
        row["missing"]   = !fs::exists(e.exe, ec)
                           || (e.kind == JaguarKind::RetroArch && !fs::exists(e.core, ec));
        list.append(row);
    }
    return list;
}

QVariantList VortexBridge::jaguarRomFolders() const {
    QVariantList list;
    for (const emu::RomDir &dir : jaguar_rom_dirs(m_jaguar)) {
        std::error_code ec;
        QVariantMap row;
        row["path"]    = QString::fromStdString(dir.path.u8string());
        row["from"]    = QString::fromStdString(dir.from);
        row["deep"]    = dir.deep;
        row["own"]     = dir.from == "Vortex";
        row["missing"] = !fs::is_directory(dir.path, ec);
        list.append(row);
    }
    return list;
}

void VortexBridge::saveJaguarSettings() {
    if (!save_jaguar_settings(m_jaguar))
        vlog::line("Atari Jaguar", "could not save atarijaguar_emulators.txt");
    emit jaguarEmulatorsChanged();
}

void VortexBridge::removeJaguarEmulator(QString id) {
    const std::string key = id.toStdString();
    auto &list = m_jaguar.emulators;
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&](const JaguarEmulator &e) { return e.id == key; }),
               list.end());
    for (auto it = m_jaguar.perGame.begin(); it != m_jaguar.perGame.end();)
        it = it->second == key ? m_jaguar.perGame.erase(it) : std::next(it);
    if (m_jaguar.defaultId == key)
        m_jaguar.defaultId = list.empty() ? std::string() : list.front().id;
    vlog::line("Atari Jaguar", "emulator removed: " + key);
    saveJaguarSettings();
}

void VortexBridge::setDefaultJaguarEmulator(QString id) {
    if (!m_jaguar.find(id.toStdString()))
        return;
    m_jaguar.defaultId = id.toStdString();
    saveJaguarSettings();
}

void VortexBridge::setGameJaguarEmulator(QString installDir, QString id) {
    const std::string key = jaguar_game_key(fs::path(installDir.toStdWString()));
    if (id.isEmpty() || !m_jaguar.find(id.toStdString()))
        m_jaguar.perGame.erase(key);
    else
        m_jaguar.perGame[key] = id.toStdString();
    saveJaguarSettings();
}

QString VortexBridge::gameJaguarEmulator(QString installDir) const {
    const auto it = m_jaguar.perGame.find(jaguar_game_key(fs::path(installDir.toStdWString())));
    return it == m_jaguar.perGame.end() ? QString() : QString::fromStdString(it->second);
}

void VortexBridge::addJaguarRomFolder(QString folderUrl) {
    const QUrl url(folderUrl);
    const QString folder = url.isLocalFile() ? url.toLocalFile() : folderUrl;
    if (folder.isEmpty())
        return;
    const fs::path dir = fs::path(folder.toStdWString()).make_preferred();
    for (const fs::path &have : m_jaguar.romFolders)
        if (QString::fromStdWString(have.wstring())
                .compare(QString::fromStdWString(dir.wstring()), Qt::CaseInsensitive) == 0)
            return;
    m_jaguar.romFolders.push_back(dir);
    vlog::line("Atari Jaguar", "ROM folder added: " + dir.u8string());
    saveJaguarSettings();
    loadGames();
}

void VortexBridge::removeJaguarRomFolder(QString folder) {
    auto &dirs = m_jaguar.romFolders;
    const auto before = dirs.size();
    dirs.erase(std::remove_if(dirs.begin(), dirs.end(),
                              [&](const fs::path &d) {
                                  return QString::fromStdWString(d.wstring())
                                             .compare(folder, Qt::CaseInsensitive) == 0;
                              }),
               dirs.end());
    if (dirs.size() == before)
        return;
    vlog::line("Atari Jaguar", "ROM folder removed: " + folder.toStdString());
    saveJaguarSettings();
    loadGames();
}

QStringList VortexBridge::jaguarEmulatorsFor(QString installDir) const {
    QStringList ids;
    const fs::path rom(installDir.toStdWString());
    for (const JaguarEmulator &e : m_jaguar.emulators)
        if (jaguar_opens(e, rom))
            ids << QString::fromStdString(e.id);
    return ids;
}

// ─────────────────────────────────────────────────────────────────────────────
// Genesis, 32X and Sega CD emulators and ROM folders -- the same page, with a
// default per console.
// ─────────────────────────────────────────────────────────────────────────────
static QVariantMap genesisEmulatorRow(const GenesisEmulator &e, const GenesisSettings &settings) {
    std::error_code ec;
    QVariantMap row;
    row["id"]        = QString::fromStdString(e.id);
    row["brand"]     = QString::fromStdString(e.brand);
    row["version"]   = QString::fromStdString(e.version);
    row["exe"]       = QString::fromStdString(e.exe.u8string());
    row["core"]      = QString::fromStdString(e.core.u8string());
    // The consoles it plays, and of those the ones it is the default for.
    QStringList plays, defaultFor;
    for (const SegaConsole console : kSegaConsoles) {
        if (!e.plays(console))
            continue;
        plays << QString::fromLatin1(sega_source(console));
        const GenesisEmulator *def = settings.emulator_for(std::string(), console);
        if (def && def->id == e.id)
            defaultFor << plays.last();
    }
    row["plays"]      = plays;
    row["defaultFor"] = defaultFor;
    row["missing"]    = !fs::exists(e.exe, ec)
                        || (e.kind == GenesisKind::RetroArch && !fs::exists(e.core, ec));
    return row;
}

QVariantList VortexBridge::genesisEmulators() const {
    QVariantList list;
    for (const GenesisEmulator &e : m_genesis.emulators)
        list.append(genesisEmulatorRow(e, m_genesis));
    return list;
}

QVariantList VortexBridge::genesisEmulatorsFor(QString source) const {
    QVariantList list;
    for (const GenesisEmulator &e : m_genesis.emulators) {
        if (!e.plays(sega_console_of(source.toStdString())))
            continue;
        QVariantMap row = genesisEmulatorRow(e, m_genesis);
        row["isDefault"] = row["defaultFor"].toStringList().contains(source);
        list.append(row);
    }
    return list;
}

QVariantList VortexBridge::genesisRomFolders() const {
    QVariantList list;
    for (const emu::RomDir &dir : genesis_rom_dirs(m_genesis)) {
        std::error_code ec;
        QVariantMap row;
        row["path"]    = QString::fromStdString(dir.path.u8string());
        row["from"]    = QString::fromStdString(dir.from);
        row["deep"]    = dir.deep;
        row["own"]     = dir.from == "Vortex";
        row["missing"] = !fs::is_directory(dir.path, ec);
        list.append(row);
    }
    return list;
}

void VortexBridge::saveGenesisSettings() {
    if (!save_genesis_settings(m_genesis))
        vlog::line("Genesis", "could not save genesis_emulators.txt");
    emit genesisEmulatorsChanged();
}

void VortexBridge::removeGenesisEmulator(QString id) {
    const std::string key = id.toStdString();
    auto &list = m_genesis.emulators;
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&](const GenesisEmulator &e) { return e.id == key; }),
               list.end());
    for (auto it = m_genesis.perGame.begin(); it != m_genesis.perGame.end();)
        it = it->second == key ? m_genesis.perGame.erase(it) : std::next(it);
    // A console whose default is gone falls to the best one left that plays it.
    add_genesis_emulators(m_genesis, {});
    vlog::line("Genesis", "emulator removed: " + key);
    saveGenesisSettings();
}

void VortexBridge::setDefaultGenesisEmulator(QString id, QString source) {
    const SegaConsole console = sega_console_of(source.toStdString());
    const GenesisEmulator *e = m_genesis.find(id.toStdString());
    if (!e || !e->plays(console))
        return;
    m_genesis.defaultIds[console] = e->id;
    saveGenesisSettings();
}

void VortexBridge::setGameGenesisEmulator(QString installDir, QString id, QString source) {
    const std::string key = genesis_game_key(fs::path(installDir.toStdWString()));
    const GenesisEmulator *e = m_genesis.find(id.toStdString());
    if (id.isEmpty() || !e || !e->plays(sega_console_of(source.toStdString())))
        m_genesis.perGame.erase(key);
    else
        m_genesis.perGame[key] = e->id;
    saveGenesisSettings();
}

QString VortexBridge::gameGenesisEmulator(QString installDir) const {
    const auto it = m_genesis.perGame.find(genesis_game_key(fs::path(installDir.toStdWString())));
    return it == m_genesis.perGame.end() ? QString() : QString::fromStdString(it->second);
}

void VortexBridge::addGenesisRomFolder(QString folderUrl) {
    const QUrl url(folderUrl);
    const QString folder = url.isLocalFile() ? url.toLocalFile() : folderUrl;
    if (folder.isEmpty())
        return;
    const fs::path dir = fs::path(folder.toStdWString()).make_preferred();
    for (const fs::path &have : m_genesis.romFolders)
        if (QString::fromStdWString(have.wstring())
                .compare(QString::fromStdWString(dir.wstring()), Qt::CaseInsensitive) == 0)
            return;
    m_genesis.romFolders.push_back(dir);
    vlog::line("Genesis", "ROM folder added: " + dir.u8string());
    saveGenesisSettings();
    loadGames();
}

void VortexBridge::removeGenesisRomFolder(QString folder) {
    auto &dirs = m_genesis.romFolders;
    const auto before = dirs.size();
    dirs.erase(std::remove_if(dirs.begin(), dirs.end(),
                              [&](const fs::path &d) {
                                  return QString::fromStdWString(d.wstring())
                                             .compare(folder, Qt::CaseInsensitive) == 0;
                              }),
               dirs.end());
    if (dirs.size() == before)
        return;
    vlog::line("Genesis", "ROM folder removed: " + folder.toStdString());
    saveGenesisSettings();
    loadGames();
}

// ─────────────────────────────────────────────────────────────────────────────
// Saturn emulators and ROM folders -- the same page.
// ─────────────────────────────────────────────────────────────────────────────
QVariantList VortexBridge::saturnEmulators() const {
    QVariantList list;
    const SaturnEmulator *def = m_saturn.emulator_for(std::string());
    for (const SaturnEmulator &e : m_saturn.emulators) {
        std::error_code ec;
        QVariantMap row;
        row["id"]        = QString::fromStdString(e.id);
        row["brand"]     = QString::fromStdString(e.brand);
        row["version"]   = QString::fromStdString(e.version);
        row["exe"]       = QString::fromStdString(e.exe.u8string());
        row["core"]      = QString::fromStdString(e.core.u8string());
        row["isDefault"] = def && def->id == e.id;
        row["missing"]   = !fs::exists(e.exe, ec)
                           || (e.kind == SaturnKind::RetroArch && !fs::exists(e.core, ec));
        list.append(row);
    }
    return list;
}

QVariantList VortexBridge::saturnRomFolders() const {
    QVariantList list;
    for (const emu::RomDir &dir : saturn_rom_dirs(m_saturn)) {
        std::error_code ec;
        QVariantMap row;
        row["path"]    = QString::fromStdString(dir.path.u8string());
        row["from"]    = QString::fromStdString(dir.from);
        row["deep"]    = dir.deep;
        row["own"]     = dir.from == "Vortex";
        row["missing"] = !fs::is_directory(dir.path, ec);
        list.append(row);
    }
    return list;
}

void VortexBridge::saveSaturnSettings() {
    if (!save_saturn_settings(m_saturn))
        vlog::line("Saturn", "could not save saturn_emulators.txt");
    emit saturnEmulatorsChanged();
}

void VortexBridge::removeSaturnEmulator(QString id) {
    const std::string key = id.toStdString();
    auto &list = m_saturn.emulators;
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&](const SaturnEmulator &e) { return e.id == key; }),
               list.end());
    for (auto it = m_saturn.perGame.begin(); it != m_saturn.perGame.end();)
        it = it->second == key ? m_saturn.perGame.erase(it) : std::next(it);
    if (m_saturn.defaultId == key)
        m_saturn.defaultId.clear();
    // The best one left becomes the default.
    add_saturn_emulators(m_saturn, {});
    vlog::line("Saturn", "emulator removed: " + key);
    saveSaturnSettings();
}

void VortexBridge::setDefaultSaturnEmulator(QString id) {
    if (!m_saturn.find(id.toStdString()))
        return;
    m_saturn.defaultId = id.toStdString();
    saveSaturnSettings();
}

void VortexBridge::setGameSaturnEmulator(QString installDir, QString id) {
    const std::string key = saturn_game_key(fs::path(installDir.toStdWString()));
    if (id.isEmpty() || !m_saturn.find(id.toStdString()))
        m_saturn.perGame.erase(key);
    else
        m_saturn.perGame[key] = id.toStdString();
    saveSaturnSettings();
}

QString VortexBridge::gameSaturnEmulator(QString installDir) const {
    const auto it = m_saturn.perGame.find(saturn_game_key(fs::path(installDir.toStdWString())));
    return it == m_saturn.perGame.end() ? QString() : QString::fromStdString(it->second);
}

void VortexBridge::addSaturnRomFolder(QString folderUrl) {
    const QUrl url(folderUrl);
    const QString folder = url.isLocalFile() ? url.toLocalFile() : folderUrl;
    if (folder.isEmpty())
        return;
    const fs::path dir = fs::path(folder.toStdWString()).make_preferred();
    for (const fs::path &have : m_saturn.romFolders)
        if (QString::fromStdWString(have.wstring())
                .compare(QString::fromStdWString(dir.wstring()), Qt::CaseInsensitive) == 0)
            return;
    m_saturn.romFolders.push_back(dir);
    vlog::line("Saturn", "ROM folder added: " + dir.u8string());
    saveSaturnSettings();
    loadGames();
}

void VortexBridge::removeSaturnRomFolder(QString folder) {
    auto &dirs = m_saturn.romFolders;
    const auto before = dirs.size();
    dirs.erase(std::remove_if(dirs.begin(), dirs.end(),
                              [&](const fs::path &d) {
                                  return QString::fromStdWString(d.wstring())
                                             .compare(folder, Qt::CaseInsensitive) == 0;
                              }),
               dirs.end());
    if (dirs.size() == before)
        return;
    vlog::line("Saturn", "ROM folder removed: " + folder.toStdString());
    saveSaturnSettings();
    loadGames();
}

// ─────────────────────────────────────────────────────────────────────────────
// Dreamcast emulators and ROM folders -- the same page.
// ─────────────────────────────────────────────────────────────────────────────
QVariantList VortexBridge::dreamcastEmulators() const {
    QVariantList list;
    const DreamcastEmulator *def = m_dreamcast.emulator_for(std::string());
    for (const DreamcastEmulator &e : m_dreamcast.emulators) {
        std::error_code ec;
        QVariantMap row;
        row["id"]        = QString::fromStdString(e.id);
        row["brand"]     = QString::fromStdString(e.brand);
        row["version"]   = QString::fromStdString(e.version);
        row["exe"]       = QString::fromStdString(e.exe.u8string());
        row["core"]      = QString::fromStdString(e.core.u8string());
        row["isDefault"] = def && def->id == e.id;
        row["missing"]   = !fs::exists(e.exe, ec)
                           || (e.kind == DreamcastKind::RetroArch && !fs::exists(e.core, ec));
        list.append(row);
    }
    return list;
}

QVariantList VortexBridge::dreamcastRomFolders() const {
    QVariantList list;
    for (const emu::RomDir &dir : dreamcast_rom_dirs(m_dreamcast)) {
        std::error_code ec;
        QVariantMap row;
        row["path"]    = QString::fromStdString(dir.path.u8string());
        row["from"]    = QString::fromStdString(dir.from);
        row["deep"]    = dir.deep;
        row["own"]     = dir.from == "Vortex";
        row["missing"] = !fs::is_directory(dir.path, ec);
        list.append(row);
    }
    return list;
}

void VortexBridge::saveDreamcastSettings() {
    if (!save_dreamcast_settings(m_dreamcast))
        vlog::line("Dreamcast", "could not save dreamcast_emulators.txt");
    emit dreamcastEmulatorsChanged();
}

void VortexBridge::removeDreamcastEmulator(QString id) {
    const std::string key = id.toStdString();
    auto &list = m_dreamcast.emulators;
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&](const DreamcastEmulator &e) { return e.id == key; }),
               list.end());
    for (auto it = m_dreamcast.perGame.begin(); it != m_dreamcast.perGame.end();)
        it = it->second == key ? m_dreamcast.perGame.erase(it) : std::next(it);
    if (m_dreamcast.defaultId == key)
        m_dreamcast.defaultId.clear();
    // The best one left becomes the default.
    add_dreamcast_emulators(m_dreamcast, {});
    vlog::line("Dreamcast", "emulator removed: " + key);
    saveDreamcastSettings();
}

void VortexBridge::setDefaultDreamcastEmulator(QString id) {
    if (!m_dreamcast.find(id.toStdString()))
        return;
    m_dreamcast.defaultId = id.toStdString();
    saveDreamcastSettings();
}

void VortexBridge::setGameDreamcastEmulator(QString installDir, QString id) {
    const std::string key = dreamcast_game_key(fs::path(installDir.toStdWString()));
    if (id.isEmpty() || !m_dreamcast.find(id.toStdString()))
        m_dreamcast.perGame.erase(key);
    else
        m_dreamcast.perGame[key] = id.toStdString();
    saveDreamcastSettings();
}

QString VortexBridge::gameDreamcastEmulator(QString installDir) const {
    const auto it = m_dreamcast.perGame.find(dreamcast_game_key(fs::path(installDir.toStdWString())));
    return it == m_dreamcast.perGame.end() ? QString() : QString::fromStdString(it->second);
}

void VortexBridge::addDreamcastRomFolder(QString folderUrl) {
    const QUrl url(folderUrl);
    const QString folder = url.isLocalFile() ? url.toLocalFile() : folderUrl;
    if (folder.isEmpty())
        return;
    const fs::path dir = fs::path(folder.toStdWString()).make_preferred();
    for (const fs::path &have : m_dreamcast.romFolders)
        if (QString::fromStdWString(have.wstring())
                .compare(QString::fromStdWString(dir.wstring()), Qt::CaseInsensitive) == 0)
            return;
    m_dreamcast.romFolders.push_back(dir);
    vlog::line("Dreamcast", "ROM folder added: " + dir.u8string());
    saveDreamcastSettings();
    loadGames();
}

void VortexBridge::removeDreamcastRomFolder(QString folder) {
    auto &dirs = m_dreamcast.romFolders;
    const auto before = dirs.size();
    dirs.erase(std::remove_if(dirs.begin(), dirs.end(),
                              [&](const fs::path &d) {
                                  return QString::fromStdWString(d.wstring())
                                             .compare(folder, Qt::CaseInsensitive) == 0;
                              }),
               dirs.end());
    if (dirs.size() == before)
        return;
    vlog::line("Dreamcast", "ROM folder removed: " + folder.toStdString());
    saveDreamcastSettings();
    loadGames();
}

// ─────────────────────────────────────────────────────────────────────────────
// CD-i emulators and ROM folders -- the same page.
// ─────────────────────────────────────────────────────────────────────────────
QVariantList VortexBridge::cdiEmulators() const {
    QVariantList list;
    const CdiEmulator *def = m_cdi.emulator_for(std::string());
    for (const CdiEmulator &e : m_cdi.emulators) {
        std::error_code ec;
        QVariantMap row;
        row["id"]        = QString::fromStdString(e.id);
        row["brand"]     = QString::fromStdString(e.brand);
        row["version"]   = QString::fromStdString(e.version);
        row["exe"]       = QString::fromStdString(e.exe.u8string());
        row["core"]      = QString::fromStdString(e.core.u8string());
        row["isDefault"] = def && def->id == e.id;
        row["missing"]   = !fs::exists(e.exe, ec)
                           || (e.kind == CdiKind::RetroArch && !fs::exists(e.core, ec));
        list.append(row);
    }
    return list;
}

QVariantList VortexBridge::cdiRomFolders() const {
    QVariantList list;
    for (const emu::RomDir &dir : cdi_rom_dirs(m_cdi)) {
        std::error_code ec;
        QVariantMap row;
        row["path"]    = QString::fromStdString(dir.path.u8string());
        row["from"]    = QString::fromStdString(dir.from);
        row["deep"]    = dir.deep;
        row["own"]     = dir.from == "Vortex";
        row["missing"] = !fs::is_directory(dir.path, ec);
        list.append(row);
    }
    return list;
}

void VortexBridge::saveCdiSettings() {
    if (!save_cdi_settings(m_cdi))
        vlog::line("CD-i", "could not save cdi_emulators.txt");
    emit cdiEmulatorsChanged();
}

void VortexBridge::removeCdiEmulator(QString id) {
    const std::string key = id.toStdString();
    auto &list = m_cdi.emulators;
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&](const CdiEmulator &e) { return e.id == key; }),
               list.end());
    for (auto it = m_cdi.perGame.begin(); it != m_cdi.perGame.end();)
        it = it->second == key ? m_cdi.perGame.erase(it) : std::next(it);
    if (m_cdi.defaultId == key)
        m_cdi.defaultId.clear();
    // The best one left becomes the default.
    add_cdi_emulators(m_cdi, {});
    vlog::line("CD-i", "emulator removed: " + key);
    saveCdiSettings();
}

void VortexBridge::setDefaultCdiEmulator(QString id) {
    if (!m_cdi.find(id.toStdString()))
        return;
    m_cdi.defaultId = id.toStdString();
    saveCdiSettings();
}

void VortexBridge::setGameCdiEmulator(QString installDir, QString id) {
    const std::string key = cdi_game_key(fs::path(installDir.toStdWString()));
    if (id.isEmpty() || !m_cdi.find(id.toStdString()))
        m_cdi.perGame.erase(key);
    else
        m_cdi.perGame[key] = id.toStdString();
    saveCdiSettings();
}

QString VortexBridge::gameCdiEmulator(QString installDir) const {
    const auto it = m_cdi.perGame.find(cdi_game_key(fs::path(installDir.toStdWString())));
    return it == m_cdi.perGame.end() ? QString() : QString::fromStdString(it->second);
}

void VortexBridge::addCdiRomFolder(QString folderUrl) {
    const QUrl url(folderUrl);
    const QString folder = url.isLocalFile() ? url.toLocalFile() : folderUrl;
    if (folder.isEmpty())
        return;
    const fs::path dir = fs::path(folder.toStdWString()).make_preferred();
    for (const fs::path &have : m_cdi.romFolders)
        if (QString::fromStdWString(have.wstring())
                .compare(QString::fromStdWString(dir.wstring()), Qt::CaseInsensitive) == 0)
            return;
    m_cdi.romFolders.push_back(dir);
    vlog::line("CD-i", "ROM folder added: " + dir.u8string());
    saveCdiSettings();
    loadGames();
}

void VortexBridge::removeCdiRomFolder(QString folder) {
    auto &dirs = m_cdi.romFolders;
    const auto before = dirs.size();
    dirs.erase(std::remove_if(dirs.begin(), dirs.end(),
                              [&](const fs::path &d) {
                                  return QString::fromStdWString(d.wstring())
                                             .compare(folder, Qt::CaseInsensitive) == 0;
                              }),
               dirs.end());
    if (dirs.size() == before)
        return;
    vlog::line("CD-i", "ROM folder removed: " + folder.toStdString());
    saveCdiSettings();
    loadGames();
}

// ─────────────────────────────────────────────────────────────────────────────
// SNES emulators and ROM folders -- the same page.
// ─────────────────────────────────────────────────────────────────────────────
QVariantList VortexBridge::snesEmulators() const {
    QVariantList list;
    const SnesEmulator *def = m_snes.emulator_for(std::string());
    for (const SnesEmulator &e : m_snes.emulators) {
        std::error_code ec;
        QVariantMap row;
        row["id"]        = QString::fromStdString(e.id);
        row["brand"]     = QString::fromStdString(e.brand);
        row["version"]   = QString::fromStdString(e.version);
        row["exe"]       = QString::fromStdString(e.exe.u8string());
        row["core"]      = QString::fromStdString(e.core.u8string());
        row["isDefault"] = def && def->id == e.id;
        row["missing"]   = !fs::exists(e.exe, ec)
                           || (e.kind == SnesKind::RetroArch && !fs::exists(e.core, ec));
        list.append(row);
    }
    return list;
}

QVariantList VortexBridge::snesRomFolders() const {
    QVariantList list;
    for (const emu::RomDir &dir : snes_rom_dirs(m_snes)) {
        std::error_code ec;
        QVariantMap row;
        row["path"]    = QString::fromStdString(dir.path.u8string());
        row["from"]    = QString::fromStdString(dir.from);
        row["deep"]    = dir.deep;
        row["own"]     = dir.from == "Vortex";
        row["missing"] = !fs::is_directory(dir.path, ec);
        list.append(row);
    }
    return list;
}

void VortexBridge::saveSnesSettings() {
    if (!save_snes_settings(m_snes))
        vlog::line("SNES", "could not save snes_emulators.txt");
    emit snesEmulatorsChanged();
}

void VortexBridge::removeSnesEmulator(QString id) {
    const std::string key = id.toStdString();
    auto &list = m_snes.emulators;
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&](const SnesEmulator &e) { return e.id == key; }),
               list.end());
    for (auto it = m_snes.perGame.begin(); it != m_snes.perGame.end();)
        it = it->second == key ? m_snes.perGame.erase(it) : std::next(it);
    if (m_snes.defaultId == key)
        m_snes.defaultId = list.empty() ? std::string() : list.front().id;
    vlog::line("SNES", "emulator removed: " + key);
    saveSnesSettings();
}

void VortexBridge::setDefaultSnesEmulator(QString id) {
    if (!m_snes.find(id.toStdString()))
        return;
    m_snes.defaultId = id.toStdString();
    saveSnesSettings();
}

void VortexBridge::setGameSnesEmulator(QString installDir, QString id) {
    const std::string key = snes_game_key(fs::path(installDir.toStdWString()));
    if (id.isEmpty() || !m_snes.find(id.toStdString()))
        m_snes.perGame.erase(key);
    else
        m_snes.perGame[key] = id.toStdString();
    saveSnesSettings();
}

QString VortexBridge::gameSnesEmulator(QString installDir) const {
    const auto it = m_snes.perGame.find(snes_game_key(fs::path(installDir.toStdWString())));
    return it == m_snes.perGame.end() ? QString() : QString::fromStdString(it->second);
}

void VortexBridge::addSnesRomFolder(QString folderUrl) {
    const QUrl url(folderUrl);
    const QString folder = url.isLocalFile() ? url.toLocalFile() : folderUrl;
    if (folder.isEmpty())
        return;
    const fs::path dir = fs::path(folder.toStdWString()).make_preferred();
    for (const fs::path &have : m_snes.romFolders)
        if (QString::fromStdWString(have.wstring())
                .compare(QString::fromStdWString(dir.wstring()), Qt::CaseInsensitive) == 0)
            return;
    m_snes.romFolders.push_back(dir);
    vlog::line("SNES", "ROM folder added: " + dir.u8string());
    saveSnesSettings();
    loadGames();
}

void VortexBridge::removeSnesRomFolder(QString folder) {
    auto &dirs = m_snes.romFolders;
    const auto before = dirs.size();
    dirs.erase(std::remove_if(dirs.begin(), dirs.end(),
                              [&](const fs::path &d) {
                                  return QString::fromStdWString(d.wstring())
                                             .compare(folder, Qt::CaseInsensitive) == 0;
                              }),
               dirs.end());
    if (dirs.size() == before)
        return;
    vlog::line("SNES", "ROM folder removed: " + folder.toStdString());
    saveSnesSettings();
    loadGames();
}

// ─────────────────────────────────────────────────────────────────────────────
// Game Boy, GBC and GBA emulators and ROM folders -- the same page. Two
// defaults: one for GB and GBC games, one for GBA games.
// ─────────────────────────────────────────────────────────────────────────────
static QVariantMap gbEmulatorRow(const GbEmulator &e, const GbSettings &settings) {
    std::error_code ec;
    const GbEmulator *defGb  = settings.emulator_for(std::string(), GbModel::GB);
    const GbEmulator *defGba = settings.emulator_for(std::string(), GbModel::GBA);
    QVariantMap row;
    row["id"]           = QString::fromStdString(e.id);
    row["brand"]        = QString::fromStdString(e.brand);
    row["version"]      = QString::fromStdString(e.version);
    row["exe"]          = QString::fromStdString(e.exe.u8string());
    row["core"]         = QString::fromStdString(e.core.u8string());
    row["playsGb"]      = true;
    row["playsGba"]     = e.plays_gba();
    row["isDefaultGb"]  = defGb && defGb->id == e.id;
    row["isDefaultGba"] = defGba && defGba->id == e.id;
    row["missing"]      = !fs::exists(e.exe, ec)
                          || (e.kind == GbKind::RetroArch && !fs::exists(e.core, ec));
    return row;
}

QVariantList VortexBridge::gbEmulators() const {
    QVariantList list;
    for (const GbEmulator &e : m_gb.emulators)
        list.append(gbEmulatorRow(e, m_gb));
    return list;
}

QVariantList VortexBridge::gbEmulatorsFor(QString installDir) const {
    const GbModel model = read_gb_rom(fs::path(installDir.toStdWString())).model;
    QVariantList list;
    for (const GbEmulator &e : m_gb.emulators)
        if (e.plays(model))
            list.append(gbEmulatorRow(e, m_gb));
    return list;
}

QVariantList VortexBridge::gbRomFolders() const {
    QVariantList list;
    for (const emu::RomDir &dir : gb_rom_dirs(m_gb)) {
        std::error_code ec;
        QVariantMap row;
        row["path"]    = QString::fromStdString(dir.path.u8string());
        row["from"]    = QString::fromStdString(dir.from);
        row["deep"]    = dir.deep;
        row["own"]     = dir.from == "Vortex";
        row["missing"] = !fs::is_directory(dir.path, ec);
        list.append(row);
    }
    return list;
}

void VortexBridge::saveGbSettings() {
    if (!save_gb_settings(m_gb))
        vlog::line("Game Boy", "could not save gameboy_emulators.txt");
    emit gbEmulatorsChanged();
}

void VortexBridge::removeGbEmulator(QString id) {
    const std::string key = id.toStdString();
    auto &list = m_gb.emulators;
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&](const GbEmulator &e) { return e.id == key; }),
               list.end());
    for (auto it = m_gb.perGame.begin(); it != m_gb.perGame.end();)
        it = it->second == key ? m_gb.perGame.erase(it) : std::next(it);
    // A default that is gone falls to the first one left that plays its model.
    if (m_gb.defaultGbId == key) {
        const GbEmulator *next = m_gb.emulator_for(std::string(), GbModel::GB);
        m_gb.defaultGbId = next ? next->id : std::string();
    }
    if (m_gb.defaultGbaId == key) {
        const GbEmulator *next = m_gb.emulator_for(std::string(), GbModel::GBA);
        m_gb.defaultGbaId = next ? next->id : std::string();
    }
    vlog::line("Game Boy", "emulator removed: " + key);
    saveGbSettings();
}

void VortexBridge::setDefaultGbEmulator(QString id, QString model) {
    const GbEmulator *e = m_gb.find(id.toStdString());
    if (!e)
        return;
    if (model == QStringLiteral("GBA")) {
        if (!e->plays_gba())
            return;
        m_gb.defaultGbaId = e->id;
    } else {
        m_gb.defaultGbId = e->id;
    }
    saveGbSettings();
}

void VortexBridge::setGameGbEmulator(QString installDir, QString id) {
    const fs::path rom(installDir.toStdWString());
    const std::string key = gb_game_key(rom);
    const GbEmulator *e = m_gb.find(id.toStdString());
    if (id.isEmpty() || !e || !e->plays(read_gb_rom(rom).model))
        m_gb.perGame.erase(key);
    else
        m_gb.perGame[key] = id.toStdString();
    saveGbSettings();
}

QString VortexBridge::gameGbEmulator(QString installDir) const {
    const auto it = m_gb.perGame.find(gb_game_key(fs::path(installDir.toStdWString())));
    return it == m_gb.perGame.end() ? QString() : QString::fromStdString(it->second);
}

void VortexBridge::addGbRomFolder(QString folderUrl) {
    const QUrl url(folderUrl);
    const QString folder = url.isLocalFile() ? url.toLocalFile() : folderUrl;
    if (folder.isEmpty())
        return;
    const fs::path dir = fs::path(folder.toStdWString()).make_preferred();
    for (const fs::path &have : m_gb.romFolders)
        if (QString::fromStdWString(have.wstring())
                .compare(QString::fromStdWString(dir.wstring()), Qt::CaseInsensitive) == 0)
            return;
    m_gb.romFolders.push_back(dir);
    vlog::line("Game Boy", "ROM folder added: " + dir.u8string());
    saveGbSettings();
    loadGames();
}

void VortexBridge::removeGbRomFolder(QString folder) {
    auto &dirs = m_gb.romFolders;
    const auto before = dirs.size();
    dirs.erase(std::remove_if(dirs.begin(), dirs.end(),
                              [&](const fs::path &d) {
                                  return QString::fromStdWString(d.wstring())
                                             .compare(folder, Qt::CaseInsensitive) == 0;
                              }),
               dirs.end());
    if (dirs.size() == before)
        return;
    vlog::line("Game Boy", "ROM folder removed: " + folder.toStdString());
    saveGbSettings();
    loadGames();
}

// ─────────────────────────────────────────────────────────────────────────────
// GameCube emulators and ROM folders -- the same page.
// ─────────────────────────────────────────────────────────────────────────────
QVariantList VortexBridge::gcEmulators() const {
    QVariantList list;
    const GcEmulator *def = m_gc.emulator_for(std::string());
    for (const GcEmulator &e : m_gc.emulators) {
        std::error_code ec;
        QVariantMap row;
        row["id"]        = QString::fromStdString(e.id);
        row["brand"]     = QString::fromStdString(e.brand);
        row["version"]   = QString::fromStdString(e.version);
        row["exe"]       = QString::fromStdString(e.exe.u8string());
        row["core"]      = QString::fromStdString(e.core.u8string());
        row["isDefault"] = def && def->id == e.id;
        row["missing"]   = !fs::exists(e.exe, ec)
                           || (e.kind == GcKind::RetroArch && !fs::exists(e.core, ec));
        // RetroArch's Dolphin core boots nothing without Dolphin's Sys folder.
        row["coreFilesMissing"] = !gc_core_files_present(e);
        list.append(row);
    }
    return list;
}

QVariantList VortexBridge::gcRomFolders() const {
    QVariantList list;
    for (const emu::RomDir &dir : gc_rom_dirs(m_gc)) {
        std::error_code ec;
        QVariantMap row;
        row["path"]    = QString::fromStdString(dir.path.u8string());
        row["from"]    = QString::fromStdString(dir.from);
        row["deep"]    = dir.deep;
        row["own"]     = dir.from == "Vortex";
        row["missing"] = !fs::is_directory(dir.path, ec);
        list.append(row);
    }
    return list;
}

void VortexBridge::saveGcSettings() {
    if (!save_gc_settings(m_gc))
        vlog::line("GameCube", "could not save gamecube_emulators.txt");
    emit gcEmulatorsChanged();
}

void VortexBridge::removeGcEmulator(QString id) {
    const std::string key = id.toStdString();
    auto &list = m_gc.emulators;
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&](const GcEmulator &e) { return e.id == key; }),
               list.end());
    for (auto it = m_gc.perGame.begin(); it != m_gc.perGame.end();)
        it = it->second == key ? m_gc.perGame.erase(it) : std::next(it);
    if (m_gc.defaultId == key)
        m_gc.defaultId = list.empty() ? std::string() : list.front().id;
    vlog::line("GameCube", "emulator removed: " + key);
    saveGcSettings();
}

void VortexBridge::setDefaultGcEmulator(QString id) {
    if (!m_gc.find(id.toStdString()))
        return;
    m_gc.defaultId = id.toStdString();
    saveGcSettings();
}

void VortexBridge::setGameGcEmulator(QString installDir, QString id) {
    const std::string key = gc_game_key(fs::path(installDir.toStdWString()));
    if (id.isEmpty() || !m_gc.find(id.toStdString()))
        m_gc.perGame.erase(key);
    else
        m_gc.perGame[key] = id.toStdString();
    saveGcSettings();
}

QString VortexBridge::gameGcEmulator(QString installDir) const {
    const auto it = m_gc.perGame.find(gc_game_key(fs::path(installDir.toStdWString())));
    return it == m_gc.perGame.end() ? QString() : QString::fromStdString(it->second);
}

void VortexBridge::addGcRomFolder(QString folderUrl) {
    const QUrl url(folderUrl);
    const QString folder = url.isLocalFile() ? url.toLocalFile() : folderUrl;
    if (folder.isEmpty())
        return;
    const fs::path dir = fs::path(folder.toStdWString()).make_preferred();
    for (const fs::path &have : m_gc.romFolders)
        if (QString::fromStdWString(have.wstring())
                .compare(QString::fromStdWString(dir.wstring()), Qt::CaseInsensitive) == 0)
            return;
    m_gc.romFolders.push_back(dir);
    vlog::line("GameCube", "ROM folder added: " + dir.u8string());
    saveGcSettings();
    loadGames();
}

void VortexBridge::removeGcRomFolder(QString folder) {
    auto &dirs = m_gc.romFolders;
    const auto before = dirs.size();
    dirs.erase(std::remove_if(dirs.begin(), dirs.end(),
                              [&](const fs::path &d) {
                                  return QString::fromStdWString(d.wstring())
                                             .compare(folder, Qt::CaseInsensitive) == 0;
                              }),
               dirs.end());
    if (dirs.size() == before)
        return;
    vlog::line("GameCube", "ROM folder removed: " + folder.toStdString());
    saveGcSettings();
    loadGames();
}

// ─────────────────────────────────────────────────────────────────────────────
// Wii emulators (Dolphin) and ROM folders -- the same page.
// ─────────────────────────────────────────────────────────────────────────────
QVariantList VortexBridge::wiiEmulators() const {
    QVariantList list;
    const WiiEmulator *def = m_wii.emulator_for();
    for (const WiiEmulator &e : m_wii.emulators) {
        std::error_code ec;
        QVariantMap row;
        row["id"]        = QString::fromStdString(e.id);
        row["brand"]     = QString::fromStdString(e.brand);
        row["version"]   = QString::fromStdString(e.version);
        row["exe"]       = QString::fromStdString(e.exe.u8string());
        row["isDefault"] = def && def->id == e.id;
        row["missing"]   = !fs::exists(e.exe, ec);
        list.append(row);
    }
    return list;
}

QVariantList VortexBridge::wiiRomFolders() const {
    QVariantList list;
    for (const emu::RomDir &dir : wii_rom_dirs(m_wii)) {
        std::error_code ec;
        QVariantMap row;
        row["path"]    = QString::fromStdString(dir.path.u8string());
        row["from"]    = QString::fromStdString(dir.from);
        row["deep"]    = dir.deep;
        row["own"]     = dir.from == "Vortex";
        row["missing"] = !fs::is_directory(dir.path, ec);
        list.append(row);
    }
    return list;
}

void VortexBridge::saveWiiSettings() {
    if (!save_wii_settings(m_wii))
        vlog::line("Wii", "could not save wii_emulators.txt");
    emit wiiEmulatorsChanged();
}

void VortexBridge::removeWiiEmulator(QString id) {
    const std::string key = id.toStdString();
    auto &list = m_wii.emulators;
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&](const WiiEmulator &e) { return e.id == key; }),
               list.end());
    if (m_wii.defaultId == key)
        m_wii.defaultId = list.empty() ? std::string() : list.front().id;
    vlog::line("Wii", "emulator removed: " + key);
    saveWiiSettings();
}

void VortexBridge::setDefaultWiiEmulator(QString id) {
    if (!m_wii.find(id.toStdString()))
        return;
    m_wii.defaultId = id.toStdString();
    saveWiiSettings();
}

void VortexBridge::addWiiRomFolder(QString folderUrl) {
    const QUrl url(folderUrl);
    const QString folder = url.isLocalFile() ? url.toLocalFile() : folderUrl;
    if (folder.isEmpty())
        return;
    const fs::path dir = fs::path(folder.toStdWString()).make_preferred();
    for (const fs::path &have : m_wii.romFolders)
        if (QString::fromStdWString(have.wstring())
                .compare(QString::fromStdWString(dir.wstring()), Qt::CaseInsensitive) == 0)
            return;
    m_wii.romFolders.push_back(dir);
    vlog::line("Wii", "ROM folder added: " + dir.u8string());
    saveWiiSettings();
    loadGames();
}

void VortexBridge::removeWiiRomFolder(QString folder) {
    auto &dirs = m_wii.romFolders;
    const auto before = dirs.size();
    dirs.erase(std::remove_if(dirs.begin(), dirs.end(),
                              [&](const fs::path &d) {
                                  return QString::fromStdWString(d.wstring())
                                             .compare(folder, Qt::CaseInsensitive) == 0;
                              }),
               dirs.end());
    if (dirs.size() == before)
        return;
    vlog::line("Wii", "ROM folder removed: " + folder.toStdString());
    saveWiiSettings();
    loadGames();
}

// ─────────────────────────────────────────────────────────────────────────────
// Wii U emulators (Cemu) and ROM folders -- the same page.
// ─────────────────────────────────────────────────────────────────────────────
QVariantList VortexBridge::wiiuEmulators() const {
    QVariantList list;
    const WiiUEmulator *def = m_wiiu.emulator_for();
    for (const WiiUEmulator &e : m_wiiu.emulators) {
        std::error_code ec;
        QVariantMap row;
        row["id"]        = QString::fromStdString(e.id);
        row["brand"]     = QString::fromStdString(e.brand);
        row["version"]   = QString::fromStdString(e.version);
        row["exe"]       = QString::fromStdString(e.exe.u8string());
        row["isDefault"] = def && def->id == e.id;
        row["missing"]   = !fs::exists(e.exe, ec);
        list.append(row);
    }
    return list;
}

QVariantList VortexBridge::wiiuRomFolders() const {
    QVariantList list;
    for (const emu::RomDir &dir : wiiu_rom_dirs(m_wiiu)) {
        std::error_code ec;
        QVariantMap row;
        row["path"]    = QString::fromStdString(dir.path.u8string());
        row["from"]    = QString::fromStdString(dir.from);
        row["deep"]    = dir.deep;
        row["own"]     = dir.from == "Vortex";
        row["missing"] = !fs::is_directory(dir.path, ec);
        list.append(row);
    }
    return list;
}

void VortexBridge::saveWiiUSettings() {
    if (!save_wiiu_settings(m_wiiu))
        vlog::line("Wii U", "could not save wiiu_emulators.txt");
    emit wiiuEmulatorsChanged();
}

void VortexBridge::removeWiiUEmulator(QString id) {
    const std::string key = id.toStdString();
    auto &list = m_wiiu.emulators;
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&](const WiiUEmulator &e) { return e.id == key; }),
               list.end());
    if (m_wiiu.defaultId == key)
        m_wiiu.defaultId = list.empty() ? std::string() : list.front().id;
    vlog::line("Wii U", "emulator removed: " + key);
    saveWiiUSettings();
}

void VortexBridge::setDefaultWiiUEmulator(QString id) {
    if (!m_wiiu.find(id.toStdString()))
        return;
    m_wiiu.defaultId = id.toStdString();
    saveWiiUSettings();
}

void VortexBridge::addWiiURomFolder(QString folderUrl) {
    const QUrl url(folderUrl);
    const QString folder = url.isLocalFile() ? url.toLocalFile() : folderUrl;
    if (folder.isEmpty())
        return;
    const fs::path dir = fs::path(folder.toStdWString()).make_preferred();
    for (const fs::path &have : m_wiiu.romFolders)
        if (QString::fromStdWString(have.wstring())
                .compare(QString::fromStdWString(dir.wstring()), Qt::CaseInsensitive) == 0)
            return;
    m_wiiu.romFolders.push_back(dir);
    vlog::line("Wii U", "ROM folder added: " + dir.u8string());
    saveWiiUSettings();
    loadGames();
}

void VortexBridge::removeWiiURomFolder(QString folder) {
    auto &dirs = m_wiiu.romFolders;
    const auto before = dirs.size();
    dirs.erase(std::remove_if(dirs.begin(), dirs.end(),
                              [&](const fs::path &d) {
                                  return QString::fromStdWString(d.wstring())
                                             .compare(folder, Qt::CaseInsensitive) == 0;
                              }),
               dirs.end());
    if (dirs.size() == before)
        return;
    vlog::line("Wii U", "ROM folder removed: " + folder.toStdString());
    saveWiiUSettings();
    loadGames();
}

// xemu and the Xbox game folders -- the same page.
QVariantList VortexBridge::xboxEmulators() const {
    QVariantList list;
    if (m_xbox.emulator) {
        const XboxEmulator &e = *m_xbox.emulator;
        std::error_code ec;
        QVariantMap row;
        row["id"]      = QString::fromStdString(e.id);
        row["brand"]   = QString::fromStdString(e.brand);
        row["version"] = QString::fromStdString(e.version);
        row["exe"]     = QString::fromStdString(e.exe.u8string());
        row["missing"] = !fs::exists(e.exe, ec);
        list.append(row);
    }
    return list;
}

QVariantList VortexBridge::xboxRomFolders() const {
    QVariantList list;
    for (const emu::RomDir &dir : xbox_rom_dirs(m_xbox)) {
        std::error_code ec;
        QVariantMap row;
        row["path"]    = QString::fromStdString(dir.path.u8string());
        row["from"]    = QString::fromStdString(dir.from);
        row["deep"]    = dir.deep;
        row["own"]     = dir.from == "Vortex";
        row["missing"] = !fs::is_directory(dir.path, ec);
        list.append(row);
    }
    return list;
}

void VortexBridge::saveXboxSettings() {
    if (!save_xbox_settings(m_xbox))
        vlog::line("Xbox", "could not save xbox_emulator.txt");
    emit xboxEmulatorChanged();
}

void VortexBridge::removeXboxEmulator() {
    if (!m_xbox.emulator)
        return;
    vlog::line("Xbox", "emulator removed: " + m_xbox.emulator->exe.u8string());
    m_xbox.emulator.reset();
    saveXboxSettings();
}

void VortexBridge::addXboxRomFolder(QString folderUrl) {
    const QUrl url(folderUrl);
    const QString folder = url.isLocalFile() ? url.toLocalFile() : folderUrl;
    if (folder.isEmpty())
        return;
    const fs::path dir = fs::path(folder.toStdWString()).make_preferred();
    for (const fs::path &have : m_xbox.romFolders)
        if (QString::fromStdWString(have.wstring())
                .compare(QString::fromStdWString(dir.wstring()), Qt::CaseInsensitive) == 0)
            return;
    m_xbox.romFolders.push_back(dir);
    vlog::line("Xbox", "ROM folder added: " + dir.u8string());
    saveXboxSettings();
    loadGames();
}

void VortexBridge::removeXboxRomFolder(QString folder) {
    auto &dirs = m_xbox.romFolders;
    const auto before = dirs.size();
    dirs.erase(std::remove_if(dirs.begin(), dirs.end(),
                              [&](const fs::path &d) {
                                  return QString::fromStdWString(d.wstring())
                                             .compare(folder, Qt::CaseInsensitive) == 0;
                              }),
               dirs.end());
    if (dirs.size() == before)
        return;
    vlog::line("Xbox", "ROM folder removed: " + folder.toStdString());
    saveXboxSettings();
    loadGames();
}

// Xenia (and the Xenia Manager it sits in) and the Xbox 360 game folders.
QVariantList VortexBridge::xbox360Emulators() const {
    QVariantList list;
    if (m_x360.emulator) {
        const Xbox360Emulator &e = *m_x360.emulator;
        std::error_code ec;
        QVariantMap row;
        row["id"]      = QString::fromStdString(e.id);
        row["brand"]   = QString::fromStdString(e.brand);
        row["version"] = QString::fromStdString(e.version);
        row["exe"]     = QString::fromStdString(e.exe.u8string());
        row["manager"] = QString::fromStdString(e.manager.u8string());
        row["missing"] = !fs::exists(e.exe, ec);
        list.append(row);
    }
    return list;
}

QVariantList VortexBridge::xbox360RomFolders() const {
    QVariantList list;
    for (const emu::RomDir &dir : xbox360_rom_dirs(m_x360)) {
        std::error_code ec;
        QVariantMap row;
        row["path"]    = QString::fromStdString(dir.path.u8string());
        row["from"]    = QString::fromStdString(dir.from);
        row["deep"]    = dir.deep;
        row["own"]     = dir.from == "Vortex";
        row["missing"] = !fs::is_directory(dir.path, ec);
        list.append(row);
    }
    return list;
}

void VortexBridge::saveXbox360Settings() {
    if (!save_xbox360_settings(m_x360))
        vlog::line("Xbox 360", "could not save xbox360_emulator.txt");
    emit xbox360EmulatorChanged();
}

void VortexBridge::removeXbox360Emulator() {
    if (!m_x360.emulator)
        return;
    vlog::line("Xbox 360", "emulator removed: " + m_x360.emulator->exe.u8string());
    m_x360.emulator.reset();
    saveXbox360Settings();
}

void VortexBridge::addXbox360RomFolder(QString folderUrl) {
    const QUrl url(folderUrl);
    const QString folder = url.isLocalFile() ? url.toLocalFile() : folderUrl;
    if (folder.isEmpty())
        return;
    const fs::path dir = fs::path(folder.toStdWString()).make_preferred();
    for (const fs::path &have : m_x360.romFolders)
        if (QString::fromStdWString(have.wstring())
                .compare(QString::fromStdWString(dir.wstring()), Qt::CaseInsensitive) == 0)
            return;
    m_x360.romFolders.push_back(dir);
    vlog::line("Xbox 360", "ROM folder added: " + dir.u8string());
    saveXbox360Settings();
    loadGames();
}

void VortexBridge::removeXbox360RomFolder(QString folder) {
    auto &dirs = m_x360.romFolders;
    const auto before = dirs.size();
    dirs.erase(std::remove_if(dirs.begin(), dirs.end(),
                              [&](const fs::path &d) {
                                  return QString::fromStdWString(d.wstring())
                                             .compare(folder, Qt::CaseInsensitive) == 0;
                              }),
               dirs.end());
    if (dirs.size() == before)
        return;
    vlog::line("Xbox 360", "ROM folder removed: " + folder.toStdString());
    saveXbox360Settings();
    loadGames();
}

// RPCS3 and the PS3 game folders besides its own list and hard drive.
QVariantList VortexBridge::ps3Emulators() const {
    QVariantList list;
    if (m_ps3.emulator) {
        const Ps3Emulator &e = *m_ps3.emulator;
        std::error_code ec;
        QVariantMap row;
        row["id"]      = QString::fromStdString(e.id);
        row["brand"]   = QString::fromStdString(e.brand);
        row["version"] = QString::fromStdString(e.version);
        row["exe"]     = QString::fromStdString(e.exe.u8string());
        row["missing"] = !fs::exists(e.exe, ec);
        list.append(row);
    }
    return list;
}

QVariantList VortexBridge::ps3RomFolders() const {
    QVariantList list;
    for (const emu::RomDir &dir : ps3_rom_dirs(m_ps3)) {
        std::error_code ec;
        QVariantMap row;
        row["path"]    = QString::fromStdString(dir.path.u8string());
        row["from"]    = QString::fromStdString(dir.from);
        row["deep"]    = dir.deep;
        row["own"]     = dir.from == "Vortex";
        row["missing"] = !fs::is_directory(dir.path, ec);
        list.append(row);
    }
    return list;
}

void VortexBridge::savePs3Settings() {
    if (!save_ps3_settings(m_ps3))
        vlog::line("PS3", "could not save ps3_emulator.txt");
    emit ps3EmulatorChanged();
}

void VortexBridge::removePs3Emulator() {
    if (!m_ps3.emulator)
        return;
    vlog::line("PS3", "emulator removed: " + m_ps3.emulator->exe.u8string());
    m_ps3.emulator.reset();
    savePs3Settings();
}

void VortexBridge::addPs3RomFolder(QString folderUrl) {
    const QUrl url(folderUrl);
    const QString folder = url.isLocalFile() ? url.toLocalFile() : folderUrl;
    if (folder.isEmpty())
        return;
    const fs::path dir = fs::path(folder.toStdWString()).make_preferred();
    for (const fs::path &have : m_ps3.romFolders)
        if (QString::fromStdWString(have.wstring())
                .compare(QString::fromStdWString(dir.wstring()), Qt::CaseInsensitive) == 0)
            return;
    m_ps3.romFolders.push_back(dir);
    vlog::line("PS3", "ROM folder added: " + dir.u8string());
    savePs3Settings();
    loadGames();
}

void VortexBridge::removePs3RomFolder(QString folder) {
    auto &dirs = m_ps3.romFolders;
    const auto before = dirs.size();
    dirs.erase(std::remove_if(dirs.begin(), dirs.end(),
                              [&](const fs::path &d) {
                                  return QString::fromStdWString(d.wstring())
                                             .compare(folder, Qt::CaseInsensitive) == 0;
                              }),
               dirs.end());
    if (dirs.size() == before)
        return;
    vlog::line("PS3", "ROM folder removed: " + folder.toStdString());
    savePs3Settings();
    loadGames();
}

// shadPS4 and the PS4 game folders, its own and Vortex's.
QVariantList VortexBridge::ps4Emulators() const {
    QVariantList list;
    if (m_ps4.emulator) {
        const Ps4Emulator &e = *m_ps4.emulator;
        const std::optional<Ps4Core> core = resolve_ps4_core(e);
        std::error_code ec;
        QVariantMap row;
        row["id"]      = QString::fromStdString(e.id);
        row["brand"]   = QString::fromStdString(e.brand);
        row["version"] = QString::fromStdString(core ? core->version : std::string());
        row["exe"]     = QString::fromStdString(e.exe.u8string());
        row["missing"] = !fs::exists(e.exe, ec);
        row["ready"]   = core.has_value();
        row["viaLauncher"] = !core || core->exe != e.exe;
        list.append(row);
    }
    return list;
}

QVariantList VortexBridge::ps4RomFolders() const {
    QVariantList list;
    for (const emu::RomDir &dir : ps4_rom_dirs(m_ps4)) {
        std::error_code ec;
        QVariantMap row;
        row["path"]    = QString::fromStdString(dir.path.u8string());
        row["from"]    = QString::fromStdString(dir.from);
        row["deep"]    = dir.deep;
        row["own"]     = dir.from == "Vortex";
        row["missing"] = !fs::is_directory(dir.path, ec);
        list.append(row);
    }
    return list;
}

void VortexBridge::savePs4Settings() {
    if (!save_ps4_settings(m_ps4))
        vlog::line("PS4", "could not save ps4_emulator.txt");
    emit ps4EmulatorChanged();
}

// Another version may have been selected in the QtLauncher, or a game folder
// added in it, since Settings last read them.
void VortexBridge::refreshPs4Version() {
    if (!m_ps4.emulator)
        return;
    const std::optional<Ps4Core> core = resolve_ps4_core(*m_ps4.emulator);
    if (core && core->version != m_ps4.emulator->version) {
        vlog::line("PS4", "shadPS4 is now " + core->version + " -- " + core->exe.u8string());
        m_ps4.emulator->version = core->version;
        savePs4Settings();
    } else {
        emit ps4EmulatorChanged();
    }
}

void VortexBridge::removePs4Emulator() {
    if (!m_ps4.emulator)
        return;
    vlog::line("PS4", "emulator removed: " + m_ps4.emulator->exe.u8string());
    m_ps4.emulator.reset();
    savePs4Settings();
}

void VortexBridge::addPs4RomFolder(QString folderUrl) {
    const QUrl url(folderUrl);
    const QString folder = url.isLocalFile() ? url.toLocalFile() : folderUrl;
    if (folder.isEmpty())
        return;
    const fs::path dir = fs::path(folder.toStdWString()).make_preferred();
    for (const fs::path &have : m_ps4.romFolders)
        if (QString::fromStdWString(have.wstring())
                .compare(QString::fromStdWString(dir.wstring()), Qt::CaseInsensitive) == 0)
            return;
    m_ps4.romFolders.push_back(dir);
    vlog::line("PS4", "game folder added: " + dir.u8string());
    savePs4Settings();
    loadGames();
}

void VortexBridge::removePs4RomFolder(QString folder) {
    auto &dirs = m_ps4.romFolders;
    const auto before = dirs.size();
    dirs.erase(std::remove_if(dirs.begin(), dirs.end(),
                              [&](const fs::path &d) {
                                  return QString::fromStdWString(d.wstring())
                                             .compare(folder, Qt::CaseInsensitive) == 0;
                              }),
               dirs.end());
    if (dirs.size() == before)
        return;
    vlog::line("PS4", "game folder removed: " + folder.toStdString());
    savePs4Settings();
    loadGames();
}

// Vita3K, and the folder its installed games are in.
QVariantList VortexBridge::vitaEmulators() const {
    QVariantList list;
    if (m_vita.emulator) {
        const VitaEmulator &e = *m_vita.emulator;
        std::error_code ec;
        QVariantMap row;
        row["id"]      = QString::fromStdString(e.id);
        row["brand"]   = QString::fromStdString(e.brand);
        row["version"] = QString::fromStdString(e.version);
        row["exe"]     = QString::fromStdString(e.exe.u8string());
        row["missing"] = !fs::exists(e.exe, ec);
        row["storage"] = QString::fromStdString(
            (vita_storage_dir(m_vita) / "ux0" / "app").u8string());
        list.append(row);
    }
    return list;
}

void VortexBridge::saveVitaSettings() {
    if (!save_vita_settings(m_vita))
        vlog::line("PS Vita", "could not save vita_emulator.txt");
    emit vitaEmulatorChanged();
}

void VortexBridge::removeVitaEmulator() {
    if (!m_vita.emulator)
        return;
    vlog::line("PS Vita", "emulator removed: " + m_vita.emulator->exe.u8string());
    m_vita.emulator.reset();
    saveVitaSettings();
}

// The config write happens immediately so the settings list updates at once;
// scanning and artwork cleanup run on a background thread because they walk
// every remaining folder and read the Steam library.
void VortexBridge::removeLocalGameDirectory(QString folderPath) {
    QUrl url(folderPath);
    QString folder = url.isLocalFile() ? url.toLocalFile() : folderPath;
    if (folder.isEmpty()) return;

    std::error_code ec;
    fs::path target    = folder.toStdString();
    fs::path canonical = fs::weakly_canonical(target, ec);
    if (ec) canonical = target;

    std::vector<fs::path> dirs = readLocalGameDirectories(m_baseDir);
    auto it = std::find(dirs.begin(), dirs.end(), canonical);
    if (it == dirs.end()) return;

    dirs.erase(it);
    writeLocalGameDirectories(dirs, m_baseDir);
    emit localDirectoriesChanged();

    const fs::path baseDir    = m_baseDir;
    const fs::path imagesRoot = baseDir / "Images";
    const QString  removedLabel = QString::fromStdString(canonical.string());

    QThread *thread = QThread::create([this, canonical, baseDir, imagesRoot, removedLabel]() {
        std::vector<temp_GameEntry> removedGames;
        scan_directory_for_games(canonical, removedGames);

        // Names still reachable after the removal keep their artwork.
        std::vector<std::string> keepNames;
        for (const fs::path &dir : readLocalGameDirectories(baseDir)) {
            std::vector<temp_GameEntry> otherGames;
            scan_directory_for_games(dir, otherGames);
            for (const temp_GameEntry &g : otherGames) keepNames.push_back(g.name);
        }
        for (const SteamGame &g : read_installed_steam_games())
            keepNames.push_back(g.name);
        // A Riot game stays listed from Riot's own install list after its
        // folder is dropped, so its artwork stays too.
        for (const RiotGame &g : read_installed_riot_games()) {
            keepNames.push_back(g.title);
            keepNames.push_back(igdb_resolve_game(g.title, false).name);
        }
        // Epic's too, listed from Epic's own manifests.
        for (const EpicGame &g : collectEpicInstalls())
            keepNames.push_back(g.displayName);

        std::vector<std::string> removedNames;
        removedNames.reserve(removedGames.size());
        for (const temp_GameEntry &g : removedGames) removedNames.push_back(g.name);

        const int artworkDeleted = delete_steamgriddb_images(removedNames, keepNames,
                                                             imagesRoot.string());
        const int gamesRemoved   = static_cast<int>(removedGames.size());

        QMetaObject::invokeMethod(this, [this, removedLabel, gamesRemoved, artworkDeleted]() {
            emit directoryRemoved(removedLabel, gamesRemoved, artworkDeleted);
            loadGames();
        }, Qt::QueuedConnection);
    });

    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
}

bool VortexBridge::addLocalGameDirectory(QString folderUrl) {
    QUrl url(folderUrl);
    QString folder = url.isLocalFile() ? url.toLocalFile() : folderUrl;
    if (folder.isEmpty()) return false;

    fs::path dir = folder.toStdString();
    std::error_code ec;
    if (!fs::exists(dir, ec) || !fs::is_directory(dir, ec)) return false;

    fs::path canonical = fs::weakly_canonical(dir, ec);
    if (ec) canonical = fs::absolute(dir, ec);
    if (ec) canonical = dir;

    std::vector<fs::path> dirs = readLocalGameDirectories(m_baseDir);
    if (std::find(dirs.begin(), dirs.end(), canonical) != dirs.end())
        return false;

    dirs.push_back(canonical);
    writeLocalGameDirectories(dirs, m_baseDir);
    emit localDirectoriesChanged();

    loadGames();
    return true;
}

// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
// First-run credentials
//
// Vortex is usable with none of these set: the Steam scan, playtime tracking
// and the local recommender never touched an API. IGDB fills in metadata and
// the Discover catalog, SteamGridDB fills in artwork. Both are free, and both
// are asked for by a wizard the user can skip entirely â€” which is why nothing
// here blocks startup or reports an error when the file is absent.
// â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€

namespace {

// The keys the wizard manages. Anything else already in .env â€” DB_PATH, a
// hand-added value â€” is preserved on write.
constexpr const char *kIgdbId     = "IGDB_CLIENT_ID";
constexpr const char *kIgdbSecret = "IGDB_CLIENT_SECRET";
constexpr const char *kSgdbKey    = "STEAMGRIDDB_API_KEY";

fs::path envFilePath(const fs::path &baseDir) {
    return analyticsDir(baseDir) / ".env";
}

// Rewrite `path` so each key in `updates` has the given value, leaving every
// other line â€” comments included â€” exactly as it was.
//
// A whole-file rewrite from a template would be simpler, but it would discard
// the comments in .env.example that tell the user where each key came from,
// and silently drop any key this build does not know about.
bool writeEnvFile(const fs::path &path, const QMap<QString, QString> &updates) {
    QStringList lines;

    QFile existing(pathToQString(path));
    if (existing.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QTextStream in(&existing);
        while (!in.atEnd()) lines << in.readLine();
        existing.close();
    }

    QSet<QString> written;
    for (QString &line : lines) {
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty() || trimmed.startsWith('#')) continue;

        const int eq = trimmed.indexOf('=');
        if (eq <= 0) continue;

        const QString key = trimmed.left(eq).trimmed();
        if (!updates.contains(key)) continue;

        line = key + "=" + updates.value(key);
        written.insert(key);
    }

    for (auto it = updates.constBegin(); it != updates.constEnd(); ++it) {
        if (written.contains(it.key())) continue;
        lines << it.key() + "=" + it.value();
    }

    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);

    // Write through a temporary and rename: a half-written .env would leave the
    // user with credentials that parse to garbage and no obvious way to tell.
    const QString finalPath = pathToQString(path);
    const QString tempPath  = finalPath + ".tmp";

    QFile out(tempPath);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate))
        return false;

    {
        QTextStream stream(&out);
        for (const QString &line : lines) stream << line << "\n";
    }
    out.close();

    QFile::remove(finalPath);
    return QFile::rename(tempPath, finalPath);
}

}  // namespace

bool VortexBridge::hasCredentials() const {
    return has_secret(kIgdbId) && has_secret(kIgdbSecret) && has_secret(kSgdbKey);
}

QVariantMap VortexBridge::credentialStatus() const {
    QVariantMap status;
    status["igdb"]        = has_secret(kIgdbId) && has_secret(kIgdbSecret);
    status["steamgriddb"] = has_secret(kSgdbKey);
    // The catalog is what Discover reads. Reported separately because having
    // IGDB keys and having actually fetched with them are different states,
    // and the wizard's last pane needs to tell them apart.
    status["catalogRefreshing"] = m_catalogRefreshing;
    // Present vs working. The Discover empty state used to key off presence
    // alone, so a user with rejected keys was advised to play more games.
    status["igdbWorks"] = m_igdbAuthOk;
    status["artworkWorks"] = m_artworkAuthOk;
    return status;
}

bool VortexBridge::saveCredentials(QString igdbClientId, QString igdbClientSecret,
                                   QString steamGridDbKey) {
    QMap<QString, QString> updates;

    // An empty field means "leave this one alone", so Settings can change one
    // key without the user re-entering the other two.
    auto put = [&updates](const char *key, const QString &value) {
        const QString trimmed = value.trimmed();
        if (!trimmed.isEmpty()) updates.insert(QString::fromLatin1(key), trimmed);
    };

    put(kIgdbId, igdbClientId);
    put(kIgdbSecret, igdbClientSecret);
    put(kSgdbKey, steamGridDbKey);

    if (updates.isEmpty()) return true;   // nothing to do, not a failure

    if (!writeEnvFile(envFilePath(m_baseDir), updates)) {
        qWarning("[Vortex] could not write analytics/.env");
        return false;
    }

    // Without this the values loaded at startup â€” an empty map on a fresh
    // install â€” stay cached and the keys just entered do nothing until the
    // launcher is restarted.
    reload_secrets();

    emit credentialsChanged();
    return true;
}

// Check the entered credentials against the live providers and report back.
//
// A wrong key used to be written and accepted in silence: every lookup failed
// for the rest of the session and the only evidence was a line in a log file
// the user had to be told to find. This answers at the moment of entry.
//
// Saving is NOT blocked on the result. A validation that fails because the
// machine is offline must not stop someone entering a key they know is good.
void VortexBridge::validateCredentials(QString igdbClientId,
                                       QString igdbClientSecret,
                                       QString steamGridDbKey) {
    // Empty means "keep what is stored", matching saveCredentials(), so the
    // probe has to test the effective values rather than only the typed ones.
    const std::string id = igdbClientId.trimmed().isEmpty()
                               ? get_secret(kIgdbId)
                               : igdbClientId.trimmed().toStdString();
    const std::string secret = igdbClientSecret.trimmed().isEmpty()
                                   ? get_secret(kIgdbSecret)
                                   : igdbClientSecret.trimmed().toStdString();
    const std::string sgdb = steamGridDbKey.trimmed().isEmpty()
                                 ? get_secret(kSgdbKey)
                                 : steamGridDbKey.trimmed().toStdString();

    QThread *thread = QThread::create([this, id, secret, sgdb]() {
        QVariantMap result;

        if (id.empty() && secret.empty()) {
            result["igdbOk"] = false;
            result["igdbDetail"] = QStringLiteral("No IGDB credentials entered.");
        } else {
            vlog::line("Credentials", "checking IGDB credentials with Twitch");
            const CredentialCheck check = igdb_probe_credentials(id, secret);
            result["igdbOk"] = check.ok;
            result["igdbRejected"] = check.rejected;
            result["igdbDetail"] = QString::fromStdString(check.detail);
            vlog::item("Credentials", "IGDB",
                       check.ok ? vlog::Status::Ok : vlog::Status::Fail,
                       check.detail);
        }

        if (sgdb.empty()) {
            result["sgdbOk"] = false;
            result["sgdbDetail"] = QStringLiteral("No SteamGridDB key entered.");
        } else {
            vlog::line("Credentials", "checking the SteamGridDB key");
            const CredentialCheck check = steamgriddb_probe_key(sgdb);
            result["sgdbOk"] = check.ok;
            result["sgdbRejected"] = check.rejected;
            result["sgdbDetail"] = QString::fromStdString(check.detail);
            vlog::item("Credentials", "SteamGridDB",
                       check.ok ? vlog::Status::Ok : vlog::Status::Fail,
                       check.detail);
        }

        QMetaObject::invokeMethod(this, [this, result]() {
            const bool igdbOk = result.value("igdbOk").toBool();
            m_igdbAuthOk = igdbOk;
            m_authBlocker = igdbOk
                ? QString()
                : result.value("igdbDetail").toString();
            emit credentialsChanged();
            emit credentialsValidated(result);

            // A key that now works deserves the fetch it was previously
            // denied, without making the user restart.
            if (igdbOk) {
                m_catalogAutoFetchClock.invalidate();
                maybeAutoFetchCatalog();
            }
        }, Qt::QueuedConnection);
    });

    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
}

// One sentence naming whatever is actually stopping metadata and Discover from
// working, or empty when nothing is. Shown on the Recommendations header, which
// is the only part of that tab guaranteed to be on screen -- the sections below
// it scroll away once the library has enough picks to fill the viewport.
QString VortexBridge::authBlocker() const {
    if (!m_authBlocker.isEmpty()) return m_authBlocker;

    if (!has_secret(kIgdbId) || !has_secret(kIgdbSecret))
        return QStringLiteral("IGDB credentials not set -- game details and "
                              "Discover are unavailable. Add them in Settings.");

    if (!m_igdbAuthOk)
        return QStringLiteral("IGDB rejected your credentials -- game details "
                              "and Discover are unavailable. Re-enter them in "
                              "Settings.");

    if (!m_artworkAuthOk)
        return QStringLiteral("SteamGridDB is refusing requests, so artwork "
                              "cannot download. Check the key in Settings.");

    return QString();
}

void VortexBridge::refreshArtwork() {
    if (m_artworkRefreshing) return;

    if (!has_secret(kSgdbKey)) {
        emit artworkRefreshFinished(
            false, QStringLiteral("No SteamGridDB key is set. Add one under Connections."));
        return;
    }

    m_artworkRefreshing   = true;
    m_artRefreshRequested = true;
    emit artworkRefreshingChanged();
    vlog::line("Artwork", "refresh asked for from Settings");
    // Queues behind a scan already running; loadGames() takes the flag.
    loadGames();
}

void VortexBridge::swapArt(QString installDir, QString slot) {
    static const QStringList slotNames{ "grid", "hero", "logo" };
    if (!slotNames.contains(slot))
        return;
    const auto found = std::find_if(
        m_internalGames.begin(), m_internalGames.end(), [&](const BridgeGame &bg) {
            return QString::compare(QString::fromStdString(bg.installDir.string()),
                                    installDir, Qt::CaseInsensitive) == 0;
        });
    if (installDir.isEmpty() || found == m_internalGames.end())
        return;

    const QString key = installDir + QLatin1Char('|') + slot;
    // Artwork is filed by title, and until a scan has asked IGDB these can
    // still take another one. Steam's and Epic's never do.
    if (!m_libraryResolved && found->customName.empty()
        && found->source != "Steam" && found->source != "Epic") {
        emit artSwapFinished(key, false, QStringLiteral("Still scanning, try again in a moment"));
        return;
    }

    // One at a time per image. By folder as well, since a game installed twice
    // has two cards on one set of art.
    const SgdbArtRequest request = artRequestOf(*found);
    const std::string folder = steamgriddb_image_folder_name(request.name);
    const QString image = QString::fromStdString(folder) + QLatin1Char('|') + slot;
    if (m_artSwaps.contains(image))
        return;
    m_artSwaps.insert(image, key);
    emit artSwapsRunningChanged();

    const fs::path gameDir = m_baseDir / "Images" / folder;
    QThread *thread = QThread::create([this, request, gameDir, folder, image, key,
                                       type = slot.toStdString()]() {
        const ArtSwapResult result =
            ::swapArt(steamGridDbSource(request, type), gameDir, type);
        vlog::item("Artwork", request.name,
                   result.changed ? vlog::Status::Ok : vlog::Status::Skipped,
                   "change " + type + ": " + result.detail);

        QMetaObject::invokeMethod(this, [this, result, gameDir, folder, image, key, type]() {
            m_artSwaps.remove(image);
            if (result.changed) {
                bumpSlotUrlRevision(gameDir, type);
                showSwappedArt(gameDir, folder);
            }
            const bool authOk = steamgriddb_last_auth_ok();
            if (m_artworkAuthOk != authOk) {
                m_artworkAuthOk = authOk;
                emit credentialsChanged();
            }
            emit artSwapsRunningChanged();
            emit artSwapFinished(key, result.changed, QString::fromStdString(result.message));
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
}

// Points every row filed under this artwork folder at what is in it now. In
// place and through artRevision, like updateGameRow(). Only the art: a scan may
// be filling in the rest of the row.
void VortexBridge::showSwappedArt(const fs::path &gameDir, const std::string &folder) {
    const auto rebind = [&](QVariantList &list) {
        QStringList dirs;
        for (QVariant &entry : list) {
            QVariantMap row = entry.toMap();
            if (steamgriddb_image_folder_name(row.value("name").toString().toStdString()) != folder)
                continue;
            for (const auto &slot : kPlayedArtSlots) {
                const QString path = findImagePath(gameDir, slot.second);
                if (!path.isEmpty())
                    row[slot.first] = path;
            }
            // As buildGameMap(): the cover stands in for a hero there is none of.
            if (findImagePath(gameDir, "hero").isEmpty())
                row["heroPath"] = row["coverPath"];
            entry = row;
            dirs << row.value("installDir").toString();
        }
        return dirs;
    };
    // What these hold of an installed game only shows once it is uninstalled,
    // so nothing is notified.
    rebind(m_playedLedger);
    rebind(m_favoriteSnapshots);

    const QStringList dirs = rebind(m_gameList);
    ++m_artRevision;
    emit artRevisionChanged();
    for (const QString &dir : dirs)
        emit gameRowChanged(dir);
}

void VortexBridge::finishArtworkRefresh(bool ok, const QString &details) {
    if (!m_artworkRefreshing) return;
    m_artworkRefreshing = false;
    emit artworkRefreshingChanged();
    emit artworkRefreshFinished(ok, details);
}

void VortexBridge::refreshCatalog() {
    if (m_catalogRefreshing) return;

    if (!has_secret(kIgdbId) || !has_secret(kIgdbSecret)) {
        emit catalogRefreshFinished(
            false, QStringLiteral("IGDB credentials are not set. Add them first."));
        return;
    }

    const std::optional<fs::path> scriptPath =
        existingPath(analyticsDir(m_baseDir) / "igdb_catalog.py");
    if (!scriptPath) {
        emit catalogRefreshFinished(
            false, QStringLiteral("igdb_catalog.py is missing from analytics/."));
        return;
    }

    m_catalogRefreshing = true;
    setCatalogProgress("Starting download", 0);
    emit catalogRefreshingChanged();

    const fs::path script = *scriptPath;
    // Every refresh -- first-run, the five-day one, the Settings button --
    // comes through here and downloads the whole pool: every platform, plus
    // the Steam step igdb_catalog.py always runs. Platforms are filtered
    // locally by recommend.py, so with nothing ticked the console rows are
    // dropped before ranking and PC picks are what a PC-only catalog gives;
    // ticking a platform later then needs no download.
    const QStringList scriptArgs{ "--refresh", "--all-platforms" };

    // Set from the script's "Steam step: complete" line (igdb_catalog.main).
    auto steamComplete = std::make_shared<std::atomic_bool>(false);

    QThread *thread = QThread::create([this, script, scriptArgs, steamComplete]() {
        QString details;

        const bool ok = runPythonScriptStreaming(
            script, scriptArgs,
            [this, steamComplete](const QString &line) {
                vlog::line("Catalog", line.toStdString());

                if (line.startsWith("Steam step: complete")) {
                    steamComplete->store(true);
                    return;
                }

                // igdb_catalog.py already prints "  fetched N games (last id â€¦)"
                // once per page, so the count comes free -- no extra output had
                // to be added to the script. The total is unknown in advance
                // (keyset paging runs until the pages stop coming), so this is
                // an honest running count rather than a percentage.
                static const QRegularExpression fetched(
                    QStringLiteral("fetched\\s+(\\d+)\\s+games"));
                const auto match = fetched.match(line);
                if (match.hasMatch()) {
                    reportCatalogProgress("Downloading games",
                                          match.captured(1).toInt());
                    return;
                }
                // The Steam step (igdb_catalog.add_steam_games): finding the
                // games popular on Steam that IGDB has too few ratings for,
                // then one batched Steam call per 100 games. The count goes in
                // the phase text and the "N games downloaded" suffix is reset
                // to 0 (hidden), since these are checks, not downloads.
                static const QRegularExpression steamChecked(
                    QStringLiteral("^Checking Steam reviews\\s+(\\d+)/(\\d+)"));
                const auto steamMatch = steamChecked.match(line);
                if (steamMatch.hasMatch()) {
                    reportCatalogProgress(QStringLiteral("Checking Steam reviews (%1 of %2)")
                                              .arg(steamMatch.captured(1), steamMatch.captured(2)),
                                          0);
                    return;
                }
                // prewarm_ai_disclosures(): the AI slop filter's Steam pages.
                static const QRegularExpression aiChecked(
                    QStringLiteral("^Checking AI disclosures\\s+(\\d+)/(\\d+)"));
                const auto aiMatch = aiChecked.match(line);
                if (aiMatch.hasMatch()) {
                    reportCatalogProgress(QStringLiteral("Checking AI disclosures (%1 of %2)")
                                              .arg(aiMatch.captured(1), aiMatch.captured(2)),
                                          0);
                    return;
                }
                if (line.startsWith("Finding Steam-popular games"))
                    reportCatalogProgress("Finding games popular on Steam", 0);
                else if (line.startsWith("Fetching time-to-beat"))
                    reportCatalogProgress("Fetching play times", -1);
                else if (line.startsWith("Normalised") || line.startsWith("Inserted"))
                    reportCatalogProgress("Saving catalog", -1);
            },
            // Two hours: the first refresh after the AI slop filter arrived
            // reads every catalog game's Steam page (~40 minutes on top of the
            // ~5 the rest takes); later ones read only new games.
            &details, 120 * 60 * 1000);

        const bool fullPool = ok && steamComplete->load();
        QMetaObject::invokeMethod(this, [this, ok, details, fullPool]() {
            m_catalogRefreshing = false;
            setCatalogProgress(QString(), 0);
            emit catalogRefreshingChanged();
            emit catalogRefreshFinished(ok, details);

            if (fullPool && !m_fullCatalogFetched) {
                m_fullCatalogFetched = true;
                saveSettings();
                emit catalogInfoChanged();
            }

            if (ok) {
                vlog::line("Catalog", fullPool ? "refresh complete"
                                               : "refresh complete, but the Steam step "
                                                 "did not finish; Steam games will be "
                                                 "retried");
                // Discover reads the catalog, so the visible list is stale
                // until the recommender runs again against the new rows.
                loadRecommendations();
            } else {
                vlog::line("Catalog", "refresh FAILED: " + details.toStdString());
            }
        }, Qt::QueuedConnection);
    });

    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
}

// The catalog is refreshed in the background once it is this old, so new
// releases and rating changes reach Discover. Matches CATALOG_REFRESH_DAYS in
// recommend.py, which reports the age this is compared against.
static constexpr double kCatalogRefreshDays = 5.0;

// Minimum gap between automatic attempts. Called after every recommendation
// run -- every heart, every mood change -- so without it a fetch that keeps
// failing (offline, IGDB down) would be retried on each one. Long enough to
// stop that, short enough that a launcher left open for days still refreshes.
static constexpr qint64 kCatalogAutoFetchRetryMs = 6LL * 60 * 60 * 1000;

// Automatic downloads allowed for an install whose catalog has never been the
// full pool (see needsFullPool below). Counted across launches.
static constexpr int kFullCatalogMaxAttempts = 3;

// Start a catalog download in the background when Discover needs one: the
// install has never had a catalog, or the one it has is kCatalogRefreshDays old.
//
// The first case exists because the first-run wizard's offer is easy to skip
// -- which is exactly what happened on the machine this was written for: the
// log showed a working library, working artwork, and a Discover section with
// nothing in it and no explanation.
//
// Deliberately silent when credentials are missing. That is not a failure, it
// is a user who has not entered keys yet, and the wizard and the Discover
// empty state both already say so.
void VortexBridge::maybeAutoFetchCatalog() {
    if (m_catalogRefreshing) return;
    if (m_catalogAutoFetchClock.isValid()
        && m_catalogAutoFetchClock.elapsed() < kCatalogAutoFetchRetryMs)
        return;

    const bool empty = m_discoverCandidateCount == 0 && m_catalogAgeDays < 0;
    const bool stale = m_catalogAgeDays >= kCatalogRefreshDays;
    // "Include all platforms" is on but the catalog holds PC games only: it was
    // fetched before the setting was switched on. Needs a catalog to exist
    // (age known) -- an empty one is the `empty` case, which already fetches
    // with the right flag.
    const bool needsPlatforms = includeAllPlatforms() && m_catalogNonPcRows == 0
                                && m_catalogAgeDays >= 0;
    // The catalog exists but has never been the full pool: it predates the
    // always-all-platforms download and the Steam step, or its Steam step
    // failed. Once per launch at most, and kFullCatalogMaxAttempts in all --
    // after that the five-day refresh is the retry.
    const bool needsFullPool = !m_fullCatalogFetched && m_catalogAgeDays >= 0
                               && m_fullCatalogAttempts < kFullCatalogMaxAttempts;
    if (!empty && !stale && !needsPlatforms && !needsFullPool) return;

    // Only a real attempt starts the retry window. Checked after the
    // empty/stale test, so a fresh catalog never pushes back the next
    // refresh by six hours.
    m_catalogAutoFetchClock.start();

    if (!has_secret(kIgdbId) || !has_secret(kIgdbSecret)) {
        vlog::line("Catalog",
                   "skipped: no IGDB credentials, so Discover stays empty "
                   "until they are entered in Settings");
        return;
    }

    // The old catalog stays in place until the new one is stored, in a single
    // transaction, so Discover keeps its picks for the whole download.
    if (stale) {
        vlog::line("Catalog",
                   "catalog is " + std::to_string(static_cast<int>(m_catalogAgeDays)) +
                   " days old; refreshing in the background");
    } else if (needsPlatforms) {
        vlog::line("Catalog",
                   "all platforms enabled; downloading console games "
                   "in the background");
    } else if (needsFullPool) {
        ++m_fullCatalogAttempts;
        saveSettings();
        vlog::line("Catalog",
                   "catalog has never held the full pool (all platforms and "
                   "Steam games); downloading it in the background, attempt " +
                   std::to_string(m_fullCatalogAttempts) + " of " +
                   std::to_string(kFullCatalogMaxAttempts));
    } else {
        vlog::line("Catalog",
                   "empty on this install; starting the one-time download "
                   "in the background");
    }
    refreshCatalog();
}

void VortexBridge::setCatalogProgress(const QString &phase, int fetched) {
    if (m_catalogPhase == phase && (fetched < 0 || m_catalogFetched == fetched))
        return;
    m_catalogPhase = phase;
    if (fetched >= 0) m_catalogFetched = fetched;
    emit catalogProgressChanged();
}

// Callable from the fetch thread; marshals onto the main thread.
void VortexBridge::reportCatalogProgress(const QString &phase, int fetched) {
    QMetaObject::invokeMethod(this, [this, phase, fetched]() {
        setCatalogProgress(phase, fetched);
    }, Qt::QueuedConnection);
}
