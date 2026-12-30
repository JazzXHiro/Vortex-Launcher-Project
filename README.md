# Vortex

A game launcher for Windows. It finds your Steam and local games, pulls artwork
and metadata, tracks playtime, and recommends what to play next.

## Download

**[Download the latest release](../../releases/latest)** — `VortexSetup.exe`,
Windows 10/11 (x64).

Installs to your user folder, so there is no admin password and no UAC prompt.
Qt, the C++ runtime and a full Python environment are bundled — nothing else to
install.

> **Windows SmartScreen will warn you.** The installer is not code-signed, so
> Windows shows *"Windows protected your PC"*. Click **More info → Run anyway**,
> or verify the download against the SHA-256 checksum published with the
> release. See [SETUP.md](SETUP.md#windows-smartscreen-warning).

New install? [SETUP.md](SETUP.md) covers first run, the optional API keys, and
troubleshooting.

## What it does

- **Finds your games.** Steam libraries are detected automatically; point it at
  a folder for anything else.
- **Plays your ROMs.** Point Vortex at an emulator and a ROM folder per console;
  the games join the library, and Uninstall deletes a game's files but never its
  saves ([details](SETUP.md#uninstalling-emulated-games)). See
  [Emulators](#emulators) for what each platform needs.
- **Artwork and metadata.** Covers, hero images and logos from SteamGridDB;
  descriptions, ratings and genres from IGDB.
- **Playtime tracking.** Per-game sessions and totals, recorded as you play.
- **Recommendations.** Ranks your own library by what you actually play — no
  API key required.
- **Discover.** Suggests games you don't own yet, from a ~5,700-title IGDB
  catalog.
- **Controller navigation.** The whole UI is usable from a gamepad.

## Emulators

Settings → Emulators has a page per platform. **SCAN FOLDER…** finds every
supported emulator in a folder, whatever the platform; **+ ADD EMULATOR** takes
one `.exe`. Where a platform has several emulators, one is the default and any
game can be given another.

Games come from the folders the emulators themselves list or last opened games
from, RetroArch's playlists, and the folders you add on the platform's page.
Folders you add are searched into subfolders.

| Platform | Emulators | Where the games come from |
|---|---|---|
| Nintendo Switch | Eden, yuzu, suyu, Sudachi, Citron, torzu, Ryujinx, Ryubing | The game folders set in the emulators; add folders there |
| Nintendo 3DS | Azahar | The game folders set in Azahar; add folders there. Titles installed from a `.cia` are not listed |
| Nintendo DS | melonDS, DeSmuME, RetroArch | Recent ROMs and ROM folders of the emulators, RetroArch's playlists, your folders. DS emulators keep no list of game folders, so add yours |
| Nintendo 64 | Gopher64, RetroArch | Gopher64's ROM folder and recent ROMs, RetroArch's playlists, your folders |
| NES / Famicom | Mesen, RetroArch | Mesen's recent files, RetroArch's playlists, your folders |
| SNES / Super Famicom | Snes9x, bsnes, Mesen, RetroArch | Recent files of the emulators, Snes9x's ROM folder, RetroArch's playlists, your folders |
| Atari 2600 | Stella, RetroArch | Stella's file list and recent ROMs, RetroArch's playlists, your folders |
| Atari 5200 | Altirra, RetroArch | Altirra's recent list, RetroArch's playlists, your folders |
| Atari 7800 | A7800, RetroArch | RetroArch's playlists, your folders. A7800 keeps no list of games |
| Atari Jaguar | BigPEmu, RetroArch | BigPEmu's recent games, RetroArch's playlists, your folders |
| Genesis / 32X / CD | BlastEm, ares, Kega Fusion, RetroArch | ares's recent games, RetroArch's playlists, your folders |
| Sega Saturn | Ymir, YabaSanshiro, Mednafen, RetroArch | Ymir's recent discs, RetroArch's playlists, your folders |
| Sega Dreamcast | Flycast, RetroArch | Flycast's game folders, RetroArch's playlists, your folders |
| Philips CD-i | openCDi, RetroArch | openCDi's recent discs, RetroArch's playlists, your folders |
| Game Boy / Color | mGBA, SameBoy, Mesen, RetroArch | mGBA's and Mesen's recent files, RetroArch's playlists, your folders |
| Game Boy Advance | mGBA, Mesen, RetroArch | The same as Game Boy; the two share a page, each with its own default |
| PlayStation | DuckStation, RetroArch | The game folders set in DuckStation, RetroArch's playlists, your folders |
| PlayStation Portable | PPSSPP, RetroArch | PPSSPP's game folder, pinned folders, recent games and memory stick, RetroArch's playlists, your folders |
| PlayStation 2 | PCSX2, RetroArch | The game folders set in PCSX2, RetroArch's playlists, your folders |
| GameCube | Dolphin, RetroArch | The game folders set in Dolphin, RetroArch's playlists, your folders |
| Wii | Dolphin | The game folders set in Dolphin, your folders |
| Wii U | Cemu | The game folders set in Cemu, games installed in it, your folders |
| Original Xbox | xemu | xemu's games folder, your folders. XISO images only; convert a Redump image first |
| Xbox 360 | Xenia, on its own or through Xenia Manager | Xenia Manager's games, Xenia's recent games, your folders. Disc images, extracted `default.xex` folders, Games on Demand and Arcade packages |
| PlayStation 3 | RPCS3 | RPCS3's game list, `games` folder and hard drive, your folders. Folders holding `PS3_GAME`, and `.iso` images |
| PlayStation 4 | shadPS4, or its QtLauncher with a version downloaded in it | The game folders set in shadPS4, your folders. Folders holding `eboot.bin`; `.pkg` files are not read |
| PS Vita | Vita3K | The games installed in Vita3K. Install a `.vpk`, `.zip` or `.pkg` there first, then rescan |

RetroArch counts as an emulator for a platform once one of these cores is
installed in it:

| Platform | RetroArch cores |
|---|---|
| Nintendo DS | melonDS DS, melonDS, DeSmuME, DeSmuME 2015 |
| Nintendo 64 | Mupen64Plus-Next, ParaLLEl N64 |
| NES / Famicom | Mesen, Nestopia, FCEUmm, QuickNES |
| SNES / Super Famicom | Snes9x, bsnes, bsnes-hd beta, Mesen-S |
| Atari 2600 / 5200 / 7800 / Jaguar | Stella / a5200 / ProSystem / Virtual Jaguar |
| Genesis | Genesis Plus GX, PicoDrive, BlastEm |
| Sega 32X | PicoDrive |
| Sega CD | Genesis Plus GX, PicoDrive |
| Sega Saturn | Beetle Saturn, YabaSanshiro, Yabause, Kronos |
| Sega Dreamcast | Flycast |
| Philips CD-i | SAME CDi, CDi 2015 (`.chd` discs only) |
| Game Boy / Color | mGBA, SameBoy |
| Game Boy Advance | mGBA |
| PlayStation | Beetle PSX HW, Beetle PSX, SwanStation, PCSX ReARMed |
| PlayStation Portable | PPSSPP, with PPSSPP's `assets` folder copied to RetroArch's `system\PPSSPP` |
| PlayStation 2 | LRPS2 |
| GameCube | Dolphin, with Dolphin's `Sys` folder in RetroArch's `system\dolphin-emu` |

Some platforms also need the console's BIOS, set up in the emulator itself:
Sega CD, Philips CD-i (`cdimono1.zip`), most Saturn emulators, and 32X games in
BlastEm. When PLAY finds one missing, Vortex says which file it is and where it
goes. Dreamcast needs none, though a few games only run with it (`dc_boot.bin`).

## Built with

| | |
|---|---|
| UI | Qt 6.11 (QML / Qt Quick), C++17 |
| Engine | C++17, Win32 + WinHTTP |
| Analytics | Python 3.12 — pandas, NumPy, scikit-learn |
| Storage | SQLite |
| Packaging | Inno Setup 6, embeddable CPython |

The launcher and the recommender are separate: a C++/QML front end over an
engine that manages the library, and a Python analytics layer that scores and
ranks it. They meet at flat-file caches and a SQLite database, which is why the
recommender can be re-run, reset or evaluated without touching the app.

## Building from source

Needs Qt 6.11 (msvc2022_64), Visual Studio 2022+ and CMake. From an **x64
Native Tools Command Prompt**:

```bash
cmake --preset Qt-Release && cmake --build out/build/release
```

Development credentials go in `analytics\.env` — copy `analytics\.env.example`
and fill it in. That file is gitignored, and the packaging script refuses to
build an installer containing one.

See [SETUP.md](SETUP.md#for-developers) for the details and
[docs/RELEASING.md](docs/RELEASING.md) for how a release is cut.

## Repository layout

```
source/      C++ engine — library scanning, Steam, IGDB, SteamGridDB, playtime
ui/          Qt Quick front end — QML views and the C++/QML bridge
analytics/   Python recommender — scoring, evaluation, IGDB catalog, SQLite
scripts/     package_release.ps1 — stages the payload, compiles the installer
installer/   vortex.iss — Inno Setup definition
third_party/ libchdr (BSD) — reads PSP serials from .chd images; see its VERSION.txt
             schibsted-grotesk (OFL) — the interface font
```

## License

Not yet licensed. Until a LICENSE file is added, default copyright applies and
the code is not licensed for reuse.
