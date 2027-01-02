# Releasing Vortex

How a Windows release is built and published. For everyday build instructions
see [SETUP.md](../SETUP.md#for-developers).

## Prerequisites

| Tool | Notes |
|---|---|
| Visual Studio 2022+ | With the C++ x64 toolset. All commands run from an **x64 Native Tools Command Prompt** — the presets use Ninja + MSVC and will not find a compiler otherwise. |
| Qt 6.11.2 msvc2022_64 | `CMakeUserPresets.json` locates it via `QTDIR`. That file is user-specific and gitignored; Qt Creator regenerates it, or copy the pattern from `CMakePresets.json`. |
| CMake + Ninja | CMake 3.16 or newer. |
| [Inno Setup 6](https://jrsoftware.org/isdl.php) | The script probes `%LocalAppData%\Programs\Inno Setup 6`, then both Program Files locations. Without it, staging still runs and the compile step is skipped with a warning. |

The packaging script downloads an embeddable CPython and the analytics wheels,
so the first run needs a network connection.

## Once: the update signing key

Installed copies update themselves from the latest GitHub release, and accept
only what is signed with one key. Make it before the first release that carries
the updater:

```bash
powershell -ExecutionPolicy Bypass -File scripts\new_update_key.ps1
```

The private half goes to `%USERPROFILE%\.vortex\update-signing.key`; the public
half into [`ui/update_key.h`](../ui/update_key.h), which you commit.

- **Back the private key up off this PC.** If it is lost, no installed copy can
  ever update itself again, and everyone has to download a new installer by hand.
- **Never commit, upload or send it.** Whoever has it can sign an update every
  copy will install.
- On a new PC, restore the file and run the script again. It never replaces a key.

## 1. Bump the version

The number in `project(...)` in [`CMakeLists.txt`](../CMakeLists.txt), and only
there: the launcher, the installer and `update.json` all take it from that.
**Commit it before packaging.** The tag has to be on a commit that says the same
version, and packaging refuses while that change is uncommitted.

A version is `1.7.0`, never `1.7.0-beta`: installed copies skip a tag they
cannot read, and also drafts and pre-releases.

**Never change `AppId`.** That GUID is how Windows recognises an upgrade of an
existing install rather than a second, parallel one. Changing it strands every
existing user with two copies of Vortex.

## 2. Build

```bash
cmake --preset Qt-Release
cmake --build out/build/release
```

Build Debug too if you are testing locally — the project convention is to keep
both current:

```bash
cmake --preset Qt-Debug
cmake --build out/build/debug
```

## 3. Package

```bash
powershell -ExecutionPolicy Bypass -File scripts\package_release.ps1
```

This stages a pruned payload from the Release build, adds the app-local VC++
runtime, builds an embeddable Python 3.12.8 with the analytics dependencies,
scans the result for credentials, and leaves four files in `dist`:

| File | What it is |
|---|---|
| `VortexSetup.exe` | The installer, for new users and for updates. |
| `VortexUpdate.exe` | Vortex's own files alone, a fraction of the size. Installed copies whose Qt, Python and other runtimes are the same take this one. It cannot be run by hand. |
| `update.json` | The version, and the size and SHA-256 of both. |
| `update.json.sig` | The signature over `update.json`. |

The runtimes count as the same when every file of them is. Package with
`-ReusePython` when `analytics/requirements.txt` has not changed: rebuilding that
tree can change it, and then everyone downloads the full installer.

| Flag | Use |
|---|---|
| `-ReusePython` | Reuse the existing `dist\payload\python` tree. The wheel bundling is by far the slowest step; skip it when only app code changed. |
| `-SkipInstaller` | Stage the payload but stop before ISCC. Useful for inspecting what would ship. |
| `-AllowDebugBuild` | Package a Debug build. The result links the debug CRT and **will not start** on a machine without Visual Studio — for local diagnosis only, never for release. |
| `-NoUpdateFiles` | Only `VortexSetup.exe`, without a signing key. Installed copies are not offered such a release. |
| `-AllowUncommitted` | Package with `CMakeLists.txt` changed but not committed. For trying things out, never for a release. |
| `-BuildDir` / `-OutDir` | Override the default `out\build\release` and `dist`. |

### The credential gate

Packaging **aborts** if an `.env` survives pruning, or if any staged file
contains something shaped like a credential assignment. This exists because
every Vortex data file resolves against the executable's directory (see
`source/app_paths.h`), so a Release build directory accumulates the developer's
own `.env`, database, playtime log and artwork.

If the gate fires, fix what put the file there. Never work around it — it is
the last check between a live IGDB secret and a public download.

## 4. Verify before publishing

Installing on your development machine proves nothing about the bundled
runtimes, because Qt and the C++ runtime are already on it. Test on a clean
Windows 10/11 x64 machine or VM with **no** Qt, Visual Studio or Python:

- The installer runs without an admin prompt and lands in
  `%LocalAppData%\Programs\Vortex`.
- The app starts, finds the Steam library, and the first-run wizard can be
  skipped entirely.
- Recommendations work — this exercises the bundled Python.
- The install folder contains **no** `.env` carrying your credentials, and
  `local_game_dirs.txt` is the blank template rather than your own paths.
- Uninstalling prompts about deleting user data and defaults to **No**.
- With the previous release installed, put the new one on GitHub (step 5) and
  update from inside Vortex. Windows' SmartScreen, Smart App Control and other
  antivirus can treat the unsigned installer differently there.

### Rehearsing an update

A build configured with `-DVORTEX_TEST_NAME=<name>` is an app of its own: other
mutexes, windows and AppId, so it installs and updates beside the real Vortex.
`-DVORTEX_TEST_VERSION=<version>` sets what it calls itself, for an old and a new
one from the same source. It takes the feed, the key and the folder for downloads
from `VORTEX_UPDATE_FEED`, `VORTEX_UPDATE_KEY` and `VORTEX_UPDATE_DIR`. Package it
with `-TestName <name> -OutDir <elsewhere> -KeyPath <a throwaway key>
-PublicKey <its public half>`, and serve the four files and a copy of GitHub's
answer from a local web server.

`VortexUpdateTest.exe` (built with `-DVORTEX_BUILD_TESTS=ON`) covers checking,
downloading and verifying, against a server that fails in every way it knows.

## 5. Publish

```bash
sha256sum dist/VortexSetup.exe
```

Tag the commit `v<version>`, create the GitHub Release as a **draft**, attach all
four files from `dist`, and publish it once they are all there. Attach
`update.json` and `update.json.sig` exactly as they are: a changed line end is
enough for every copy to refuse the update.

Publishing is what reaches people: running copies see it within six hours, and
the release notes are what they read when asked whether to install it. Deleting
the release, or marking it a pre-release, stops it being offered.

The installers are release assets, never committed files — `dist/` is
gitignored, and at 170 MB or more the full one is past GitHub's 100 MB blob limit
while sitting well inside the 2 GB limit for release assets.

Include in the release notes:

- The SHA-256, so users can verify the download.
- A line about the SmartScreen warning and the *More info → Run anyway* path.
  The build is unsigned, and this is the most common reason an install fails
  for someone.

## Note on end-user documentation

`package_release.ps1` copies `SETUP.md` into the payload as `README.md`, so it
ships inside the install folder. Edits to end-user setup instructions belong in
`SETUP.md`, not in this file or the repository `README.md`.
