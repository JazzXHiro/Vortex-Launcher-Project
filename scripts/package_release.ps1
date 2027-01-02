<#
.SYNOPSIS
    Stage a clean, secret-free payload from a Release build and compile the installer.

.DESCRIPTION
    Produces dist\VortexSetup.exe -- a per-user installer that leaves the
    recipient with a working application: no Python install, no database
    server, no command line.

    The Release build directory is not shippable as-is. It carries debug
    symbols, CMake/Ninja scaffolding, and -- because every Vortex data file
    resolves against the executable's own directory (see app_paths.h) -- the
    developer's *personal* runtime state: their Steam library snapshot,
    playtime log, wishlist, downloaded artwork, and analytics\.env with live
    IGDB, SteamGridDB and Postgres credentials in it.

    Stages:
      1. validate the build (Release, Qt deployed)
      2. copy and prune
      3. add the app-local VC++ runtime
      4. build the embeddable Python tree with the analytics dependencies
      5. refuse to continue if anything sensitive survived
      6. compile the installer
      7. compile VortexUpdate.exe, Vortex's own files alone, for copies that
         already have the same Qt and Python
      8. describe and sign both in update.json, which is what an installed
         Vortex checks for (docs\RELEASING.md)

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File scripts\package_release.ps1

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File scripts\package_release.ps1 -SkipInstaller
#>
[CmdletBinding()]
param(
    [string] $BuildDir,
    [string] $OutDir,
    # Stage the payload but stop before compiling the installer.
    [switch] $SkipInstaller,
    # Reuse an already-built payload\python tree. The Python bundle is the slow
    # part of packaging (a few hundred MB of wheels); this skips rebuilding it
    # when only the app changed.
    [switch] $ReusePython,
    # Package a Debug build anyway. The result will not start on a machine
    # without Visual Studio -- see the ucrtbased.dll check below.
    [switch] $AllowDebugBuild,
    # Package with CMakeLists.txt changed but not committed. For trying things
    # out: a release made this way has a tag that does not say its version.
    [switch] $AllowUncommitted,
    # Only the installer. Installed copies will not be offered this release.
    [switch] $NoUpdateFiles,
    # The private key updates are signed with; see new_update_key.ps1.
    [string] $KeyPath = (Join-Path $env:USERPROFILE '.vortex\update-signing.key'),
    # A rehearsal: a build configured with -DVORTEX_TEST_NAME, packaged as an
    # app of its own that installs beside the real one. -PublicKey is then the
    # throwaway key's, in place of the one in ui\update_key.h.
    [string] $TestName,
    [string] $PublicKey
)

$ErrorActionPreference = 'Stop'

$RepoRoot = Split-Path -Parent $PSScriptRoot
if (-not $BuildDir) { $BuildDir = Join-Path $RepoRoot 'out\build\release' }
if (-not $OutDir)   { $OutDir   = Join-Path $RepoRoot 'dist' }

$StageDir  = Join-Path $OutDir 'payload'
$CacheDir  = Join-Path $OutDir '.cache'
$IssPath   = Join-Path $RepoRoot 'installer\vortex.iss'

# Pinned rather than "latest": the embeddable build and the wheels have to
# agree on an ABI tag, and a silent minor bump is exactly the kind of thing
# that produces an installer that only fails on someone else's machine.
$PythonVersion = '3.12.8'
$PythonZipUrl  = "https://www.python.org/ftp/python/$PythonVersion/python-$PythonVersion-embed-amd64.zip"
$GetPipUrl     = 'https://bootstrap.pypa.io/get-pip.py'

function Write-Step($message) { Write-Host "==> $message" -ForegroundColor Cyan }
function Write-Note($message) { Write-Host "    $message" -ForegroundColor DarkGray }


# ---------------------------------------------------------------------------
# 1. Validate the build we are about to package
# ---------------------------------------------------------------------------
Write-Step "Checking build output in $BuildDir"

if (-not (Test-Path $BuildDir)) {
    throw "Build directory not found: $BuildDir`nConfigure and build Release first, from an x64 Native Tools prompt:`n    cmake --preset Qt-Release`n    cmake --build out/build/release"
}

$LauncherExe = Join-Path $BuildDir 'VortexLauncher.exe'
if (-not (Test-Path $LauncherExe)) {
    throw "VortexLauncher.exe not found in $BuildDir -- the build did not complete."
}

# The background tracker the launcher starts on close when tray tracking is on.
# Without it the setting silently does nothing on the recipient's machine.
$TrayExe = Join-Path $BuildDir 'VortexTray.exe'
if (-not (Test-Path $TrayExe)) {
    throw "VortexTray.exe not found in $BuildDir -- build the VortexTray target (building VortexLauncher builds it)."
}
$trayText = [System.Text.Encoding]::ASCII.GetString([System.IO.File]::ReadAllBytes($TrayExe))
if ($trayText -match 'ucrtbased\.dll' -and -not $AllowDebugBuild) {
    throw "$TrayExe is a DEBUG build (imports ucrtbased.dll). Build Release instead."
}
Remove-Variable trayText
Write-Note 'Found VortexTray.exe'

# A Debug build imports ucrtbased.dll, which ships only with the Windows SDK
# and is not redistributable. Catching it here beats the recipient seeing
# "ucrtbased.dll was not found" and concluding the app is broken.
$exeBytes = [System.IO.File]::ReadAllBytes($LauncherExe)
$exeText  = [System.Text.Encoding]::ASCII.GetString($exeBytes)
$isDebugBuild = $exeText -match 'ucrtbased\.dll'
Remove-Variable exeBytes, exeText

if ($isDebugBuild) {
    if (-not $AllowDebugBuild) {
        throw "$LauncherExe is a DEBUG build (imports ucrtbased.dll).`nIt cannot run on a machine without Visual Studio installed.`nBuild Release instead, or pass -AllowDebugBuild if you really mean it."
    }
    Write-Warning 'Packaging a Debug build. This will NOT start on a clean machine.'
}

$qtCore = @(Get-ChildItem -Path $BuildDir -Filter 'Qt6Core*.dll' -ErrorAction SilentlyContinue)
if ($qtCore.Count -eq 0) {
    throw "No Qt6Core DLL beside the executable -- windeployqt did not run.`nReconfigure with -DVORTEX_DEPLOY_QT=ON and make sure windeployqt is findable."
}
Write-Note "Found $($qtCore[0].Name)"

# The trailer players and the Steam sign-in page. Without these the launcher
# still starts and the details page still loads, so nothing fails until a
# recipient clicks a trailer: Qt WebView's WebView2 backend for
# YouTubePlayer.qml (the Edge runtime itself ships with Windows), the FFmpeg
# backend for TrailerPlayer.qml's Steam streams, and Chromium's helper process
# and data files for SteamLogin.qml. windeployqt supplies them all; a build
# that predates the trailers, or a deploy that skipped WebEngine or WebView,
# does not.
$TrailerRuntime = @(
    'Qt6WebView.dll',
    'Qt6WebViewQuick.dll',
    'webview\qtwebview_webview2.dll',
    'QtWebEngineProcess.exe',
    'Qt6WebEngineCore.dll',
    'resources\qtwebengine_resources.pak',
    'resources\icudtl.dat',
    'resources\v8_context_snapshot.bin',
    'translations\qtwebengine_locales\en-US.pak',
    'multimedia\ffmpegmediaplugin.dll',
    'avcodec-*.dll', 'avformat-*.dll', 'avutil-*.dll', 'swresample-*.dll', 'swscale-*.dll'
)
$missing = @($TrailerRuntime | Where-Object { -not (Test-Path (Join-Path $BuildDir $_)) })
if ($missing.Count -gt 0) {
    throw "The trailer runtime is incomplete in $BuildDir -- missing:`n    $($missing -join "`n    ")`nRebuild Release so windeployqt deploys Qt WebView, Qt WebEngine and Qt Multimedia."
}
Write-Note 'Found the WebView, WebEngine and FFmpeg runtime for trailers'

# The installer's version is project() in CMakeLists.txt, read from this build's
# cache rather than the source: the cache holds the number the launcher was
# compiled with, so the installer and the settings panel can never disagree.
$CMakeCache = Join-Path $BuildDir 'CMakeCache.txt'
$versionLine = if (Test-Path $CMakeCache) {
    Select-String -Path $CMakeCache -Pattern '^CMAKE_PROJECT_VERSION:STATIC=(.+)$' | Select-Object -First 1
}
if (-not $versionLine) {
    throw "No CMAKE_PROJECT_VERSION in $CMakeCache -- reconfigure the build so the installer has a version."
}
$AppVersion = $versionLine.Matches[0].Groups[1].Value.Trim()

# A test build looks for its updates wherever it is told to and answers to names
# of its own. It must never reach anyone.
function Get-CacheValue($name) {
    $line = Select-String -Path $CMakeCache -Pattern "^${name}:[A-Z]+=(.*)$" | Select-Object -First 1
    if ($line) { $line.Matches[0].Groups[1].Value.Trim() } else { '' }
}
$buildTestName = Get-CacheValue 'VORTEX_TEST_NAME'
if ($buildTestName -ne "$TestName") {
    throw "$BuildDir is configured with VORTEX_TEST_NAME='$buildTestName', but this is packaging '$TestName'.`nReconfigure with -DVORTEX_TEST_NAME= for a release."
}
if ($TestName) {
    $testVersion = Get-CacheValue 'VORTEX_TEST_VERSION'
    if ($testVersion) { $AppVersion = $testVersion }
    if ($OutDir -eq (Join-Path $RepoRoot 'dist')) { throw 'Give a rehearsal an -OutDir of its own.' }
}

# The tag on GitHub, the installer and the launcher all have to say one version:
# a release that disagrees with itself is refused by every copy it is offered to.
$source = [regex]::Match([System.IO.File]::ReadAllText((Join-Path $RepoRoot 'CMakeLists.txt')),
                         'project\([^)]*?VERSION\s+([0-9.]+)')
if (-not $source.Success) { throw 'No version in project() in CMakeLists.txt.' }
if (-not $TestName -and $source.Groups[1].Value -ne $AppVersion) {
    throw "CMakeLists.txt says $($source.Groups[1].Value), but $BuildDir was built as $AppVersion. Rebuild Release first."
}
if (-not $TestName -and -not $AllowUncommitted) {
    $changed = & git -C $RepoRoot status --porcelain -- CMakeLists.txt
    if ($LASTEXITCODE -ne 0) { throw 'git could not say whether CMakeLists.txt is committed.' }
    if ($changed) {
        throw "CMakeLists.txt has changes that are not committed, so the commit you tag would not say version $AppVersion.`nCommit them first, or pass -AllowUncommitted to try things out."
    }
}
Write-Note "Version $AppVersion (from CMakeLists.txt)"

# What installs an update on the recipient's PC.
$UpdaterExe = Join-Path $BuildDir 'VortexUpdater.exe'
if (-not (Test-Path $UpdaterExe)) {
    throw "VortexUpdater.exe not found in $BuildDir -- build the VortexUpdater target (building VortexLauncher builds it)."
}

# Signing is checked now, not after ten minutes of packaging: the key is there,
# it is the one in ui\update_key.h, and that is the one built into the launcher.
if (-not $NoUpdateFiles -and -not $SkipInstaller) {
    if (-not $TestName) {
        $PublicKey = [regex]::Match([System.IO.File]::ReadAllText((Join-Path $RepoRoot 'ui\update_key.h')),
                                    'VORTEX_UPDATE_PUBLIC_KEY "([0-9a-f]*)"').Groups[1].Value
        if (-not $PublicKey) {
            throw "ui\update_key.h has no key, so copies installed from this could never update themselves.`nRun scripts\new_update_key.ps1 once, commit the header and rebuild, or pass -NoUpdateFiles."
        }
        $launcherText = [System.Text.Encoding]::ASCII.GetString([System.IO.File]::ReadAllBytes($LauncherExe))
        if (-not $launcherText.Contains($PublicKey)) {
            throw "$LauncherExe was built before ui\update_key.h got its key. Rebuild Release."
        }
        Remove-Variable launcherText
    }
    if (-not (Test-Path $KeyPath)) {
        throw "The update signing key is not at $KeyPath. Restore it from your backup (see scripts\new_update_key.ps1), or pass -NoUpdateFiles."
    }
    Add-Type -AssemblyName System.Core
    $signingKey = [System.Security.Cryptography.CngKey]::Import(
        [Convert]::FromBase64String([System.IO.File]::ReadAllText($KeyPath).Trim()),
        [System.Security.Cryptography.CngKeyBlobFormat]::EccPrivateBlob)
    $signingPublic = ($signingKey.Export([System.Security.Cryptography.CngKeyBlobFormat]::EccPublicBlob)[8..71] |
        ForEach-Object { $_.ToString('x2') }) -join ''
    if ($signingPublic -ne $PublicKey) {
        throw "$KeyPath is not the key installed copies trust. Nothing signed with it would be accepted."
    }
    Write-Note 'The update signing key matches'
}


# ---------------------------------------------------------------------------
# 2. Copy the build output to a clean staging folder
# ---------------------------------------------------------------------------
Write-Step "Staging into $StageDir"

$pythonBackup = $null
if ($ReusePython -and (Test-Path (Join-Path $StageDir 'python\python.exe'))) {
    $pythonBackup = Join-Path $OutDir '.python-reuse'
    if (Test-Path $pythonBackup) { Remove-Item -Recurse -Force $pythonBackup }
    Move-Item (Join-Path $StageDir 'python') $pythonBackup
    Write-Note 'preserved existing python/ for reuse'
}

if (Test-Path $StageDir) { Remove-Item -Recurse -Force $StageDir }
New-Item -ItemType Directory -Force -Path $StageDir | Out-Null
Copy-Item -Path (Join-Path $BuildDir '*') -Destination $StageDir -Recurse -Force

# Legendary ships beside the launcher (tools\legendary\). The build copies it
# from the source tree when it is there; a checkout that never fetched it gets
# the pinned, hash-checked build now, so no package goes out without it.
$stageLegendary = Join-Path $StageDir 'tools\legendary\legendary.exe'
if (-not (Test-Path $stageLegendary)) {
    Write-Note 'Legendary missing from the build -- fetching the pinned release'
    & (Join-Path $PSScriptRoot 'fetch_legendary.ps1')
    $srcLegendary = Join-Path (Split-Path -Parent $PSScriptRoot) 'tools\legendary'
    New-Item -ItemType Directory -Force (Join-Path $StageDir 'tools\legendary') | Out-Null
    Copy-Item -Path (Join-Path $srcLegendary '*') -Destination (Join-Path $StageDir 'tools\legendary') -Force
}
Write-Note ("Legendary: " + ((Get-FileHash -Algorithm SHA256 $stageLegendary).Hash.ToLowerInvariant()))


# ---------------------------------------------------------------------------
# 3. What gets pruned
# ---------------------------------------------------------------------------
$ArtifactDirs = @(
    'CMakeFiles', '.cmake', '.qt', '.rcc', 'meta_types', 'qmltypes',
    'Testing', 'VortexLauncher_autogen', 'VortexCLI_autogen', 'VortexTray_autogen',
    'VortexUpdater_autogen', 'vortex_chd_autogen', 'qmltooling'
)
# The tests', when the build has them.
$ArtifactDirs += @(Get-ChildItem $BuildDir -Directory -Filter 'Vortex*Test_autogen' | ForEach-Object { $_.Name })
$ArtifactFiles = @(
    '*.pdb', '*.ilk', '*.exp', '*.lib', '*.obj', '*.lnk',
    'CMakeCache.txt', '.ninja_deps', '.ninja_log', 'build.ninja',
    'VSInheritEnvironments.txt', 'cmake_install.cmake',
    'vortexlauncher_qmltyperegistrations.cpp',
    # windeployqt --compiler-runtime drops the redistributable installer beside
    # the exe as well as the DLLs. It needs administrator rights, so a per-user
    # install can never run it -- section 4 deploys the DLLs app-local instead.
    'vc_redist.x64.exe',
    # The tests, when the build has them.
    'Vortex*Test.exe'
)

# The developer's own runtime state. Every one of these is written by the
# launcher beside the exe. Shipping them hands over a snapshot of the
# developer's library and playtime, and gives the recipient a first launch
# pre-populated with games they do not own.
# cover_http_cache holds the cover art the details and Browse pages fetched.
# logs holds Legendary's raw output per Epic install, naming the developer's
# games and folders. cover_thumbs is the library's covers, and the *_roms
# folders hold copies of the developer's ROMs made for some emulators.
$PersonalDirs  = @('Images', 'CandidateImages', 'cover_http_cache', 'cover_thumbs', 'logs',
                   'atari7800_roms', 'atarijaguar_roms', 'genesis_roms')
$PersonalFiles = @(
    'installed_games.txt', 'wishlist.json', 'favorite_snapshots.json',
    # The played-games ledger: every game the developer has ever launched,
    # with hours and artwork paths. Same class of data as wishlist.json.
    'played_games.json',
    # Games marked played by hand on the Browse page, games removed from the
    # library, and the artwork URLs looked up for them -- all specific to the
    # developer's library, like the ledger above.
    'manual_played.txt', 'removed_games.json', 'live_artwork.json',
    # Titles the user typed over the scanned ones, keyed by install path.
    'name_overrides.txt',
    # Exes Vortex watched start a game, and the games whose PrismLauncher
    # history has been imported -- the latter would stop the recipient's own
    # Minecraft history from ever being imported.
    'launcher_exes.txt', 'launcher_imports.txt',
    # VortexTray.exe's state: the library it watches, the sessions open right
    # now, the exes launchers were seen running outside their folders, and
    # sessions it is waiting to ask about.
    'tray_watchlist.txt', 'tray_sessions.txt', 'outside_games.txt',
    # What an interrupted save of those, or of the playtime totals, leaves.
    'tray_watchlist.txt.tmp', 'tray_sessions.txt.tmp', 'playtime_stats.txt.tmp',
    'unassigned_sessions.txt',
    # The developer's Steam account: games they own, games shared to them by
    # family, and the artwork looked up for both.
    # The caches are per account, with the Steam id in the name.
    'steam_owned_cache*.json', 'owned_steam_art.json', 'steam_family_cache*.json',
    # The emulators set up for each platform, and the ROM folders.
    '*_emulator.txt', '*_emulators.txt', 'mednafen_fullscreen.cfg',
    # Games marked finished, and playtime set by hand.
    'finished_games.json', 'playtime_edits.txt',
    # The profile page: the developer's name and pictures, and which of their
    # Steam apps are not games.
    'profile.json', 'profile_*.png', 'app_types.json',
    # The Library filter panel's records: when each game was added, how much
    # room it takes, and which IGDB game each owned one is.
    'library_added.json', 'install_sizes.json', 'owned_igdb_ids.json',
    # The developer's Epic account: the games it owns.
    'epic_owned_cache.json',
    # Store pages fetched for the details page, for games in this library.
    'details_cache.json',
    'playtime_sessions.log', 'playtime_stats.txt',
    'preferences.json', 'settings.json',
    'igdb_cache.txt', 'exe_cache.txt', 'game_metadata.txt',
    'local_game_dirs.txt',
    # The diagnostic log. Names every game the developer owns and every folder
    # they scanned, so it is personal data as much as any cache; the recipient
    # gets a fresh one on first launch.
    'vortex.log'
)

# Secrets and generated state under analytics\.
# .env holds a live IGDB client secret, SteamGridDB API key and (historically)
# a Postgres password. .igdb_token.json is a cached OAuth bearer token. The
# database and the model files are rebuilt on the recipient's machine --
# and recommendations.json describes the developer's taste.
# feedback_events.log is the same class of thing: a line per recommendation the
# developer was shown, clicked or launched, sitting there until sync_local_data.py
# folds it into the database.
$AnalyticsSecretFiles = @(
    'analytics\.env',
    'analytics\.igdb_token.json',
    'analytics\recommendations.json',
    'analytics\recommendations_meta.json',
    'analytics\feedback_events.log',
    'analytics\model\model_manifest.json',
    'analytics\vortex.sqlite3',
    'analytics\vortex.sqlite3-wal',
    'analytics\vortex.sqlite3-shm'
)
$AnalyticsSecretGlobs = @(
    @{ Dir = 'analytics\model'; Filter = '*.pkl' }
)

Write-Step 'Removing build artifacts, personal data and secrets'

foreach ($name in ($ArtifactDirs + $PersonalDirs)) {
    $path = Join-Path $StageDir $name
    if (Test-Path $path) {
        Remove-Item -Recurse -Force $path
        Write-Note "removed dir  $name"
    }
}

foreach ($pattern in ($ArtifactFiles + $PersonalFiles)) {
    Get-ChildItem -Path $StageDir -Filter $pattern -File -Force -ErrorAction SilentlyContinue |
        ForEach-Object {
            Remove-Item -Force $_.FullName
            Write-Note "removed file $($_.Name)"
        }
}

foreach ($relative in $AnalyticsSecretFiles) {
    $path = Join-Path $StageDir $relative
    if (Test-Path $path) {
        Remove-Item -Force $path
        Write-Note "removed      $relative"
    }
}

foreach ($glob in $AnalyticsSecretGlobs) {
    $dir = Join-Path $StageDir $glob.Dir
    if (Test-Path $dir) {
        Get-ChildItem -Path $dir -Filter $glob.Filter -File -Force -ErrorAction SilentlyContinue |
            ForEach-Object {
                Remove-Item -Force $_.FullName
                Write-Note "removed      $($glob.Dir)\$($_.Name)"
            }
    }
}

Get-ChildItem -Path $StageDir -Directory -Recurse -Force -Filter '__pycache__' -ErrorAction SilentlyContinue |
    ForEach-Object {
        Remove-Item -Recurse -Force $_.FullName
        Write-Note "removed dir  $($_.FullName.Substring($StageDir.Length + 1))"
    }


# ---------------------------------------------------------------------------
# 4. App-local VC++ runtime
# ---------------------------------------------------------------------------
# The exe imports MSVCP140.dll and VCRUNTIME140*.dll. windeployqt's
# --compiler-runtime did not supply them here, and the redistributable
# installer needs administrator rights that a per-user install does not have --
# so deploy them beside the executable, which Microsoft permits and which
# needs no elevation.
Write-Step 'Adding the VC++ runtime'

$vcRedistRoot = Get-ChildItem 'C:\Program Files\Microsoft Visual Studio\*\*\VC\Redist\MSVC\*\x64\Microsoft.VC*.CRT' -Directory -ErrorAction SilentlyContinue |
    Sort-Object FullName -Descending | Select-Object -First 1

if ($vcRedistRoot) {
    # Only what the binaries actually import, plus the two the CRT pulls in
    # transitively. Copying the whole folder would add OpenMP and C++/CLI
    # support libraries nothing here references.
    $needed = @('msvcp140.dll', 'msvcp140_1.dll', 'msvcp140_2.dll',
                'msvcp140_atomic_wait.dll', 'msvcp140_codecvt_ids.dll',
                'vcruntime140.dll', 'vcruntime140_1.dll', 'concrt140.dll')
    foreach ($dll in $needed) {
        $src = Join-Path $vcRedistRoot.FullName $dll
        if (Test-Path $src) {
            Copy-Item $src (Join-Path $StageDir $dll) -Force
            Write-Note "copied       $dll"
        }
    }
} else {
    Write-Warning 'VC++ redist folder not found. The installer will rely on the recipient already having the runtime.'
}


# ---------------------------------------------------------------------------
# The ._pth file, and why it is rewritten rather than appended to
# ---------------------------------------------------------------------------
# The embeddable distribution ships with site-packages disabled: its ._pth has
# "import site" commented out and does not list Lib\site-packages. Without that
# edit pip installs successfully and then every import of numpy fails at
# runtime -- the classic silent failure of this approach.
#
# A ._pth file also REPLACES sys.path entirely, including the rule that normally
# puts a script's own directory on it. Without the analytics hop every analytics
# script dies on "No module named 'db'", and only ever on the recipient's
# machine: a developer running the same script with a normal Python install has
# the script directory added for them.
#
# The entry is rewritten, not appended. A shipped v1.1.0 build carried
# "..<BEL>nalytics" in its ._pth -- a literal 0x07 byte where an escaped
# backslash belonged -- which put a nonexistent directory on sys.path and killed
# Sync, Recommendations, Catalog and Explain on every install. Appending the
# correct line would have left the corrupt one sitting beside it.
#
# The hop uses a forward slash deliberately: Windows accepts it, and it leaves
# no backslash escape for a future editor or generator to eat the same way.
function Repair-PythonPth {
    param([Parameter(Mandatory)] [string] $PythonDir)

    $pthFile = Get-ChildItem -Path $PythonDir -Filter 'python*._pth' | Select-Object -First 1
    if (-not $pthFile) { throw "No python*._pth in the embeddable distribution -- layout changed." }

    $analyticsEntry = '../analytics'
    $sitePackages   = 'Lib' + [char]0x5C + 'site-packages'

    $pth = @(@(Get-Content $pthFile.FullName) |
        ForEach-Object { if ($_ -match '^\s*#\s*import\s+site\s*$') { 'import site' } else { $_ } } |
        Where-Object { $_ -notmatch 'nalytics\s*$' })

    if ($pth -notcontains $sitePackages) { $pth += $sitePackages }
    if ($pth -notcontains 'import site') { $pth += 'import site' }
    $pth += $analyticsEntry

    Set-Content -Path $pthFile.FullName -Value $pth -Encoding ascii

    # Assert what the old code merely assumed. A control byte is precisely the
    # defect described above; an analytics hop that resolves nowhere is the
    # symptom it produced on the recipient's machine.
    $written = @(Get-Content $pthFile.FullName)

    foreach ($line in $written) {
        if ($line -match '[\x00-\x08\x0B\x0C\x0E-\x1F]') {
            throw "$($pthFile.Name) contains a control character in '$line'.`nThat is a corrupted escape sequence -- refusing to ship a broken sys.path."
        }
    }

    $resolved = Join-Path $PythonDir $analyticsEntry
    if (-not (Test-Path $resolved)) {
        throw "$($pthFile.Name) puts '$analyticsEntry' on sys.path, but that resolves to '$resolved', which does not exist.`nThe analytics scripts would fail with ModuleNotFoundError on every install."
    }

    Write-Note "patched $($pthFile.Name): site-packages + analytics on sys.path"
}


# ---------------------------------------------------------------------------
# 5. Bundled Python
# ---------------------------------------------------------------------------
$PythonDir = Join-Path $StageDir 'python'

if ($pythonBackup) {
    Move-Item $pythonBackup $PythonDir
    Write-Step 'Reusing existing Python bundle (-ReusePython)'
    # A reused tree keeps whatever ._pth it was built with, which is how a
    # corrupt analytics hop survived into a shipped installer. Repair it here
    # too -- the rewrite is idempotent and costs nothing.
    Repair-PythonPth -PythonDir $PythonDir
} else {
    Write-Step "Building the Python $PythonVersion bundle"
    New-Item -ItemType Directory -Force -Path $CacheDir | Out-Null

    $zipPath    = Join-Path $CacheDir "python-$PythonVersion-embed-amd64.zip"
    $getPipPath = Join-Path $CacheDir 'get-pip.py'

    if (-not (Test-Path $zipPath)) {
        Write-Note "downloading $PythonZipUrl"
        Invoke-WebRequest -Uri $PythonZipUrl -OutFile $zipPath -UseBasicParsing
    } else {
        Write-Note 'using cached embeddable zip'
    }
    if (-not (Test-Path $getPipPath)) {
        Write-Note "downloading $GetPipUrl"
        Invoke-WebRequest -Uri $GetPipUrl -OutFile $getPipPath -UseBasicParsing
    }

    New-Item -ItemType Directory -Force -Path $PythonDir | Out-Null
    Expand-Archive -Path $zipPath -DestinationPath $PythonDir -Force

    Repair-PythonPth -PythonDir $PythonDir

    $pythonExe = Join-Path $PythonDir 'python.exe'
    Write-Note 'bootstrapping pip'
    & $pythonExe $getPipPath --no-warn-script-location 2>&1 | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "get-pip.py failed with exit code $LASTEXITCODE" }

    $requirements = Join-Path $RepoRoot 'analytics\requirements.txt'
    Write-Note "installing $requirements (this is the slow part)"
    & $pythonExe -m pip install --no-warn-script-location --no-compile -r $requirements
    if ($LASTEXITCODE -ne 0) { throw "pip install failed with exit code $LASTEXITCODE" }

    # Trim what the recipient will never execute. pip and setuptools are only
    # needed to build this tree; the test suites inside numpy/pandas/sklearn
    # are a large fraction of their footprint.
    Write-Note 'trimming the bundle'
    $sitePackages = Join-Path $PythonDir 'Lib\site-packages'
    foreach ($junk in @('pip', 'pip-*.dist-info', 'setuptools', 'setuptools-*.dist-info',
                        '_distutils_hack', 'pkg_resources', 'wheel', 'wheel-*.dist-info')) {
        Get-ChildItem -Path $sitePackages -Filter $junk -Force -ErrorAction SilentlyContinue |
            ForEach-Object { Remove-Item -Recurse -Force $_.FullName }
    }
    Get-ChildItem -Path $sitePackages -Directory -Recurse -Force -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -in @('tests', 'test', '__pycache__') } |
        ForEach-Object { Remove-Item -Recurse -Force $_.FullName -ErrorAction SilentlyContinue }
}

# Prove the bundle works before it goes anywhere near an installer. A tree
# that cannot import sklearn is the single most likely packaging defect, and
# it would otherwise surface only on the recipient's machine.
Write-Step 'Verifying the Python bundle'
$check = & (Join-Path $PythonDir 'python.exe') -c "import sklearn, pandas, numpy, sqlite3, joblib, requests, dotenv, db, config, model; print(sklearn.__version__)" 2>&1
if ($LASTEXITCODE -ne 0) {
    throw "The bundled interpreter cannot import the analytics dependencies:`n$check"
}
Write-Note "sklearn $check -- imports OK"


# ---------------------------------------------------------------------------
# 6. First-run files
# ---------------------------------------------------------------------------
Write-Step 'Adding first-run files'

# A blank template. The developer's copy points at D:\Games, which will not
# exist on the recipient's machine.
$gameDirsTemplate = @(
    '# Local Game Directories',
    '# One folder per line. The launcher scans each for game executables.',
    '# Steam games are found automatically and do not belong here.',
    '#',
    '# Example:',
    '# C:\Games'
)
Set-Content -Path (Join-Path $StageDir 'local_game_dirs.txt') -Value $gameDirsTemplate -Encoding utf8
Write-Note 'wrote        local_game_dirs.txt (blank template)'

$readmeSource = Join-Path $RepoRoot 'SETUP.md'
if (Test-Path $readmeSource) {
    Copy-Item $readmeSource (Join-Path $StageDir 'README.md') -Force
    Write-Note 'copied       README.md'
}

# libchdr and the decoders it bundles are linked into the exes (PSP serials
# from .chd and .cso images); their BSD notices travel with the binaries.
# (The miniz bundled there is under the Unlicense and needs none.)
$chdRoot = Join-Path $RepoRoot 'third_party\libchdr'
$licenseDir = Join-Path $StageDir 'licenses\libchdr'
New-Item -ItemType Directory -Force -Path $licenseDir | Out-Null
foreach ($pair in @(
        @('LICENSE.txt',                      'libchdr.txt'),
        @('deps\zstd-1.6.0\LICENSE',          'zstd.txt'),
        @('deps\lzma-26.02\LICENSE',          'lzma.txt'))) {
    $src = Join-Path $chdRoot $pair[0]
    if (-not (Test-Path $src)) { throw "third_party\libchdr\$($pair[0]) is missing: the package must carry its license." }
    Copy-Item $src (Join-Path $licenseDir $pair[1]) -Force
}
Write-Note 'copied       licenses\libchdr'

# The interface font is embedded in VortexLauncher.exe; its license must travel
# with it.
$fontLicense = Join-Path $RepoRoot 'third_party\schibsted-grotesk\OFL.txt'
if (-not (Test-Path $fontLicense)) { throw "third_party\schibsted-grotesk\OFL.txt is missing: the package must carry the font's license." }
$fontLicenseDir = Join-Path $StageDir 'licenses\schibsted-grotesk'
New-Item -ItemType Directory -Force -Path $fontLicenseDir | Out-Null
Copy-Item $fontLicense $fontLicenseDir -Force
Write-Note 'copied       licenses\schibsted-grotesk'

$envExample = Join-Path $StageDir 'analytics\.env.example'
if (-not (Test-Path $envExample)) {
    throw "analytics\.env.example is missing from the payload. The first-run wizard writes .env from it, so the package is unusable without it."
}


# ---------------------------------------------------------------------------
# 7. Refuse to ship if anything sensitive survived
# ---------------------------------------------------------------------------
Write-Step 'Scanning for leaked secrets'

$leaks = @(Get-ChildItem -Path $StageDir -Recurse -File -Force -ErrorAction SilentlyContinue |
    Where-Object {
        $_.Name -eq '.env' -or
        $_.Extension -eq '.pdb' -or
        $_.Name -like '*token*' -or
        $_.Name -eq 'recommendations.json' -or
        $_.Name -eq 'feedback_events.log' -or
        $_.Name -like 'vortex.sqlite3*' -or
        # .pkl anywhere except inside the bundled interpreter, where joblib and
        # sklearn legitimately ship sample data.
        ($_.Extension -eq '.pkl' -and $_.FullName -notlike "$PythonDir*")
    })

# Every data file the launcher writes lands beside the exe, so one added to the
# app but not to $PersonalFiles would ship. Only the blank template belongs here.
# No picture of ours sits beside the exe either: one there is the profile's.
$leaks += @(Get-ChildItem -Path $StageDir -File -Force |
    Where-Object {
        @('.txt', '.json', '.log', '.cfg', '.tmp', '.png') -contains $_.Extension -and
        $_.Name -ne 'local_game_dirs.txt'
    })

if ($leaks.Count -gt 0) {
    $leaks | ForEach-Object { Write-Host "    LEAK: $($_.FullName)" -ForegroundColor Red }
    throw "Refusing to package: $($leaks.Count) sensitive file(s) survived pruning."
}

# Belt and braces: look for an assignment that actually has a value on the
# right-hand side. .env.example and the README are allowed to name the keys,
# and config.py reads them through os.getenv, so those are exempt. The bundled
# interpreter is skipped -- it is thousands of third-party files and none of
# them came from this repo.
$textExtensions = @('.txt', '.json', '.py', '.md', '.log', '.sql', '.ini', '.cfg')
$suspects = @()

Get-ChildItem -Path $StageDir -Recurse -File -Force -ErrorAction SilentlyContinue |
    Where-Object { $_.FullName -notlike "$PythonDir*" } |
    Where-Object { $textExtensions -contains $_.Extension } |
    Where-Object { $_.Name -ne '.env.example' -and $_.Name -ne 'README.md' } |
    ForEach-Object {
        $file = $_
        Select-String -Path $file.FullName -Pattern 'IGDB_CLIENT_SECRET|STEAMGRIDDB_API_KEY|IGDB_CLIENT_ID|DB_PASSWORD' -ErrorAction SilentlyContinue |
            ForEach-Object {
                $line = $_.Line.Trim()
                if ($line -match '=\s*\S' -and $line -notmatch 'os\.getenv|getenv|^#|^//|^\*') {
                    $suspects += "$($file.FullName): $line"
                }
            }
    }

if ($suspects.Count -gt 0) {
    $suspects | ForEach-Object { Write-Host "    SUSPECT: $_" -ForegroundColor Yellow }
    throw 'Refusing to package: found what looks like a credential assignment. Review the lines above.'
}

Write-Note 'clean'


# ---------------------------------------------------------------------------
# 8. What the runtimes are
# ---------------------------------------------------------------------------
# Qt, Python and the rest are nine tenths of the download and rarely change.
# runtime.id is a fingerprint of all of them; an installed copy whose own is the
# same takes VortexUpdate.exe, which leaves them out. Whatever is not named here
# as Vortex's own counts as runtime, so a file this does not know about costs a
# bigger download, never a missing file.
Write-Step 'Fingerprinting the runtimes'

$OwnFiles = @('VortexLauncher.exe', 'VortexTray.exe', 'VortexCLI.exe', 'VortexUpdater.exe',
              'README.md', 'local_game_dirs.txt')
$OwnDirs  = @('Vortex', 'analytics', 'licenses')
$runtimeLines = New-Object System.Collections.Generic.List[string]
$ownPaths     = New-Object System.Collections.Generic.List[string]
foreach ($file in (Get-ChildItem -Path $StageDir -Recurse -File -Force)) {
    $relative = $file.FullName.Substring($StageDir.Length + 1)
    if (($OwnFiles -contains $relative) -or ($OwnDirs -contains $relative.Split('\')[0])) {
        $ownPaths.Add($relative)
    } elseif ($file.Extension -ne '.pyc') {
        # Python's bytecode is dated, so it differs every time and never matters.
        $runtimeLines.Add($relative.ToLowerInvariant() + ' ' + (Get-FileHash -Algorithm SHA256 -LiteralPath $file.FullName).Hash)
    }
}
$runtimeLines.Sort([System.StringComparer]::Ordinal)
$sha = [System.Security.Cryptography.SHA256]::Create()
$RuntimeId = (($sha.ComputeHash([System.Text.Encoding]::UTF8.GetBytes($runtimeLines -join "`n")) |
    ForEach-Object { $_.ToString('x2') }) -join '').Substring(0, 32)
[System.IO.File]::WriteAllText((Join-Path $StageDir 'runtime.id'), "$RuntimeId`n")
Write-Note "$RuntimeId ($($runtimeLines.Count) runtime files, $($ownPaths.Count) of Vortex's own)"


# ---------------------------------------------------------------------------
# 9. Report and compile the installer
# ---------------------------------------------------------------------------
$files = @(Get-ChildItem -Path $StageDir -Recurse -File -Force)
$size  = ($files | Measure-Object -Property Length -Sum).Sum
Write-Step ("Payload: {0} files, {1:N1} MB" -f $files.Count, ($size / 1MB))
Write-Note $StageDir

if ($SkipInstaller) {
    Write-Host "`nStopped before the installer (-SkipInstaller). Payload is at $StageDir" -ForegroundColor Green
    return
}

# LocalAppData first: Inno Setup's own installer offers a per-user mode
# (/CURRENTUSER) that needs no administrator rights, which is how it gets
# installed on a machine where the developer cannot elevate.
$iscc = @(
    "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe",
    "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe",
    "$env:ProgramFiles\Inno Setup 6\ISCC.exe"
) | Where-Object { Test-Path $_ } | Select-Object -First 1

if (-not $iscc) {
    Write-Warning 'Inno Setup 6 not found, so the installer was not compiled.'
    Write-Host    '  Install it from https://jrsoftware.org/isdl.php and re-run,'
    Write-Host    '  or compile manually:'
    Write-Host    "      ISCC.exe /DPayloadDir=`"$StageDir`" /DAppVersion=$AppVersion `"$IssPath`""
    Write-Host "`nThe payload itself is complete and verified at $StageDir" -ForegroundColor Green
    return
}

Write-Step 'Compiling the installer'
$isccArgs = @("/DAppVersion=$AppVersion", "/O$OutDir")
if ($TestName) { $isccArgs += "/DTestName=$TestName" }
& $iscc /Qp "/DPayloadDir=$StageDir" @isccArgs $IssPath
if ($LASTEXITCODE -ne 0) { throw "ISCC failed with exit code $LASTEXITCODE" }

$setup = Join-Path $OutDir 'VortexSetup.exe'
if (-not (Test-Path $setup)) { throw "ISCC finished without making $setup" }

# From an earlier run, and signed for that one's installer.
foreach ($name in @('VortexUpdate.exe', 'update.json', 'update.json.sig')) {
    $old = Join-Path $OutDir $name
    if (Test-Path $old) { Remove-Item -Force $old }
}

if ($NoUpdateFiles) {
    Write-Host ("`nDone. {0} ({1:N1} MB), without update files" -f $setup, ((Get-Item $setup).Length / 1MB)) -ForegroundColor Green
    return
}


# ---------------------------------------------------------------------------
# 10. The app-only update
# ---------------------------------------------------------------------------
Write-Step 'Compiling the app-only update'

$AppStageDir = Join-Path $OutDir 'payload-app'
if (Test-Path $AppStageDir) { Remove-Item -Recurse -Force $AppStageDir }
foreach ($relative in ($ownPaths + 'runtime.id')) {
    # Setup never puts this one over the user's; see vortex.iss.
    if ($relative -eq 'local_game_dirs.txt') { continue }
    $target = Join-Path $AppStageDir $relative
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
    Copy-Item -LiteralPath (Join-Path $StageDir $relative) $target -Force
}
& $iscc /Qp "/DPayloadDir=$AppStageDir" "/DAppOnly=$RuntimeId" @isccArgs $IssPath
if ($LASTEXITCODE -ne 0) { throw "ISCC failed with exit code $LASTEXITCODE on the app-only update" }
$update = Join-Path $OutDir 'VortexUpdate.exe'


# ---------------------------------------------------------------------------
# 11. update.json and its signature
# ---------------------------------------------------------------------------
# The signature is over the file's exact bytes: uploading it any way that changes
# a line end breaks it.
Write-Step 'Signing update.json'

function Get-PackageEntry($kind, $path, $payload, $runtime) {
    $entry = [ordered]@{
        kind   = $kind
        file   = Split-Path -Leaf $path
        size   = (Get-Item $path).Length
        sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $path).Hash.ToLowerInvariant()
        installedSize = (Get-ChildItem -Path $payload -Recurse -File -Force | Measure-Object -Property Length -Sum).Sum
    }
    if ($runtime) { $entry.runtime = $runtime }
    $entry
}
$manifest = [ordered]@{
    format   = 1
    version  = $AppVersion
    packages = @(
        (Get-PackageEntry 'full' $setup $StageDir $null),
        (Get-PackageEntry 'app' $update $AppStageDir $RuntimeId)
    )
}
$bytes = (New-Object System.Text.UTF8Encoding($false)).GetBytes((ConvertTo-Json $manifest -Depth 5) + "`n")
$signer = New-Object System.Security.Cryptography.ECDsaCng($signingKey)
$signer.HashAlgorithm = [System.Security.Cryptography.CngAlgorithm]::Sha256
$signature = $signer.SignData($bytes)
if (-not $signer.VerifyData($bytes, $signature)) { throw 'The signature does not verify. Nothing was written.' }
[System.IO.File]::WriteAllBytes((Join-Path $OutDir 'update.json'), $bytes)
[System.IO.File]::WriteAllText((Join-Path $OutDir 'update.json.sig'),
                               ((($signature | ForEach-Object { $_.ToString('x2') }) -join '') + "`n"))

Write-Host "`nDone. Attach all four to the GitHub release v${AppVersion}:" -ForegroundColor Green
foreach ($name in @('VortexSetup.exe', 'VortexUpdate.exe', 'update.json', 'update.json.sig')) {
    $path = Join-Path $OutDir $name
    Write-Host ("    {0,-18} {1,8:N1} MB" -f $name, ((Get-Item $path).Length / 1MB))
}
Write-Host 'People installing for the first time need only VortexSetup.exe.' -ForegroundColor Green
