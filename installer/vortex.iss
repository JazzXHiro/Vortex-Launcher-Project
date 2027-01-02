; Inno Setup script for Vortex.
;
; Build with:  scripts\package_release.ps1   (which stages the payload first)
; or directly: ISCC.exe /DPayloadDir=..\dist\payload /DAppVersion=1.6.2 installer\vortex.iss
;
; AppVersion has no default. It is project() in CMakeLists.txt, which the
; packaging script reads from the build's CMakeCache.txt and passes in, so the
; number is bumped in one place only.
;
; ---------------------------------------------------------------------------
; Why this is a per-user install
; ---------------------------------------------------------------------------
; Vortex resolves every data file against the directory holding the executable
; -- see source/app_paths.h, which documents that as a deliberate decision so
; the CLI and the launcher can never disagree about where their data lives.
;
; That makes Program Files the wrong target: the app would install fine and
; then silently fail to write preferences.json, Images/ and its database,
; because a standard user cannot write there. Installing under LocalAppData
; keeps the directory writable, and has the pleasant side effect of needing no
; administrator rights and showing no UAC prompt.
;
; It is also why the VC++ runtime is deployed app-local (the DLLs sit beside
; the exe) rather than by running the redistributable installer: that installer
; requires administrator rights, which a per-user install does not have.

#ifndef PayloadDir
  #define PayloadDir "..\dist\payload"
#endif

#ifndef AppVersion
  #error AppVersion is not defined -- build with scripts\package_release.ps1, or pass /DAppVersion=<version from CMakeLists.txt>
#endif

; The app-only update (VortexUpdate.exe): Vortex's own files without Qt, Python
; and the other runtimes, for an install that already has the same ones.
; package_release.ps1 stages it and passes /DAppOnly=<runtime fingerprint>.
#ifdef AppOnly
  #define OutputName "VortexUpdate"
#else
  #define OutputName "VortexSetup"
#endif

; A test installer (/DTestName=...) must never touch a real install: it gets a
; name, an AppId, mutexes and folders of its own. See docs/RELEASING.md.
#ifdef TestName
  #define AppName      "Vortex " + TestName
  #define AppIdValue   "{{5D0C1B7E-93A4-4C0F-8E57-6A1F2B9D7C30}-" + TestName
  #define NameSuffix   "." + TestName
  #define LocalFolder  "VortexLauncher" + NameSuffix
#else
  #define AppName      "Vortex"
; Keep this GUID stable forever -- it is how Windows recognises an upgrade of
; an existing install rather than a second, parallel one.
  #define AppIdValue   "{{8F3A5C21-7D4E-4B96-9E15-2C7A0D6B8E43}"
  #define NameSuffix   ""
  #define LocalFolder  "VortexLauncher"
#endif
#define AppPublisher   "Vortex"
#define AppExeName     "VortexLauncher.exe"

[Setup]
AppId={#AppIdValue}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher={#AppPublisher}
DefaultDirName={localappdata}\Programs\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
DisableDirPage=no
UninstallDisplayIcon={app}\{#AppExeName}
UninstallDisplayName={#AppName}

; No administrator rights, no UAC prompt. See the header comment.
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog

; The launcher, and VortexTray.exe, the background tracker it hands over to
; when closed with tray tracking on (source/tray_main.cpp). Setup asks for both
; to be closed before it replaces their files. VortexUpdater.exe has waited for
; both to go before it runs Setup silently.
AppMutex=Local\Vortex.Launcher{#NameSuffix},Local\Vortex.Tray{#NameSuffix}
; Held while Setup runs: one Setup at a time, and a launcher or tray started
; half way through waits rather than locking the files being replaced.
SetupMutex=Local\Vortex.Setup{#NameSuffix}

ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible

; The payload is dominated by the bundled Python (numpy, pandas, scikit-learn)
; and Qt WebEngine's Chromium for the Steam sign-in page (Qt6WebEngineCore.dll
; alone is ~200 MB). Both compress well but slowly. LZMA2/max is worth the
; packaging time to keep the download reasonable.
Compression=lzma2/max
SolidCompression=yes
OutputDir=..\dist
OutputBaseFilename={#OutputName}
WizardStyle=modern

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
; The whole staged payload: the launcher, the Qt runtime (including WebEngine's
; QtWebEngineProcess.exe and resources\, and the FFmpeg media backend the
; trailers play through), the app-local VC++ runtime, the bundled Python
; interpreter and the analytics scripts.
;
; YouTube trailers play in the system's Edge WebView2 runtime through Qt
; WebView, which needs nothing installed: WebView2 ships with Windows 10 and
; 11. It keeps a browser profile (cache, cookies) under
; %LOCALAPPDATA%\VortexLauncher\WebView2, which [UninstallDelete] removes.
;
; The staging script guarantees this tree contains no .env, no database and no
; personal data -- it refuses to produce a payload otherwise.
Source: "{#PayloadDir}\*"; DestDir: "{app}"; Excludes: "\local_game_dirs.txt"; Flags: ignoreversion recursesubdirs createallsubdirs

; The list of folders the user added games from. Shipped as a blank template,
; so it goes in on a first install only: every upgrade used to replace the
; user's own list with it. Uninstalling leaves it to DeleteUserData below.
#ifndef AppOnly
Source: "{#PayloadDir}\local_game_dirs.txt"; DestDir: "{app}"; Flags: onlyifdoesntexist uninsneveruninstall
#endif

[UninstallDelete]
; The YouTube trailer player's WebView2 profile -- see [Files].
Type: filesandordirs; Name: "{localappdata}\{#LocalFolder}\WebView2"
; Downloaded updates (ui/update_manager.cpp).
Type: filesandordirs; Name: "{localappdata}\{#LocalFolder}\Updates"

#ifndef TestName
[Registry]
; "Start with Windows" (Settings > General) writes this value from the app.
; Nothing is written here; the entry only takes it out again on uninstall.
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: none; ValueName: "VortexTray"; Flags: uninsdeletevalue
; An update that was cut short waits here for the next sign-in
; (source/updater_main.cpp).
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\RunOnce"; ValueType: none; ValueName: "VortexUpdate"; Flags: uninsdeletevalue

[UninstallRun]
; The tray holds its own exe open, so it has to go before its files can.
Filename: "{sys}\taskkill.exe"; Parameters: "/F /IM VortexTray.exe"; Flags: runhidden; RunOnceId: "StopVortexTray"
#endif

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\{#AppExeName}"
Name: "{group}\{cm:UninstallProgram,{#AppName}}"; Filename: "{uninstallexe}"
Name: "{userdesktop}\{#AppName}"; Filename: "{app}\{#AppExeName}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#AppExeName}"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent

[Code]
{ ------------------------------------------------------------------------- }
{ Updates: VortexUpdater.exe runs this installer silently and draws the      }
{ progress itself, so it passes its window as /UPDATERWND and is posted each }
{ step, in thousandths. Without the parameter nothing here does anything.    }
{ ------------------------------------------------------------------------- }

var
  UpdaterWnd: Longint;
  UpdaterMsg: Longint;
  LastProgress: Integer;

function InitializeSetup(): Boolean;
#ifdef AppOnly
var
  Installed: AnsiString;
  Dir: String;
#endif
begin
  Result := True;
  LastProgress := -1;
  UpdaterWnd := StrToIntDef(ExpandConstant('{param:UPDATERWND|0}'), 0);
  if UpdaterWnd <> 0 then
    UpdaterMsg := RegisterWindowMessage('Vortex.Updater.Progress');

#ifdef AppOnly
  { This one carries no Qt and no Python, so it is only good on top of an
    install whose runtimes are the ones it was built against. }
  Dir := ExpandConstant('{param:DIR|}');
  Installed := '';
  if (Dir = '') or not LoadStringFromFile(AddBackslash(Dir) + 'runtime.id', Installed)
     or (Trim(String(Installed)) <> '{#AppOnly}') then
  begin
    SuppressibleMsgBox('This update is applied by Vortex itself and cannot be run on its own.' + #13#10 + #13#10 +
                       'Download VortexSetup.exe to install or repair Vortex.',
                       mbCriticalError, MB_OK, IDOK);
    Result := False;
  end;
#endif
end;

procedure CurInstallProgressChanged(CurProgress, MaxProgress: Integer);
var
  Now: Integer;
begin
  if (UpdaterWnd = 0) or (MaxProgress <= 0) then
    exit;
  { Divided first: the byte count times a thousand overflows an Integer. }
  Now := CurProgress div ((MaxProgress div 1000) + 1);
  if Now <> LastProgress then
  begin
    LastProgress := Now;
    PostMessage(UpdaterWnd, UpdaterMsg, Now, 0);
  end;
end;

{ ------------------------------------------------------------------------- }
{ Uninstall: the data Vortex generated is NOT ours to delete silently.       }
{                                                                           }
{ Playtime history in particular cannot be reconstructed from anything else, }
{ so ask before removing it. Inno only removes files it installed, so        }
{ without this these would simply be orphaned in place.                     }
{ ------------------------------------------------------------------------- }

procedure DeleteUserData();
var
  AppDir: String;
begin
  AppDir := ExpandConstant('{app}');

  { Artwork and candidate art -- re-downloadable, but only with an API key. }
  DelTree(AppDir + '\Images', True, True, True);
  DelTree(AppDir + '\CandidateImages', True, True, True);
  DelTree(AppDir + '\cover_http_cache', True, True, True);
  DelTree(AppDir + '\cover_thumbs', True, True, True);

  { The analytics database and anything derived from it. }
  DeleteFile(AppDir + '\analytics\vortex.sqlite3');
  DeleteFile(AppDir + '\analytics\vortex.sqlite3-wal');
  DeleteFile(AppDir + '\analytics\vortex.sqlite3-shm');
  DeleteFile(AppDir + '\analytics\recommendations.json');
  DeleteFile(AppDir + '\analytics\recommendations_meta.json');
  DeleteFile(AppDir + '\analytics\.igdb_token.json');
  DelTree(AppDir + '\analytics\model\*.pkl', False, True, False);

  { Which recommendations were shown, clicked and launched. sync_local_data.py
    truncates this once it has folded the events into the database rather than
    deleting it, so an install always has one sitting there to clean up. }
  DeleteFile(AppDir + '\analytics\feedback_events.log');

  { Credentials. }
  DeleteFile(AppDir + '\analytics\.env');

  { Library state and history. }
  DeleteFile(AppDir + '\playtime_sessions.log');
  DeleteFile(AppDir + '\playtime_stats.txt');
  DeleteFile(AppDir + '\preferences.json');
  DeleteFile(AppDir + '\settings.json');
  DeleteFile(AppDir + '\wishlist.json');
  DeleteFile(AppDir + '\favorite_snapshots.json');
  DeleteFile(AppDir + '\played_games.json');
  DeleteFile(AppDir + '\manual_played.txt');
  DeleteFile(AppDir + '\removed_games.json');
  DeleteFile(AppDir + '\live_artwork.json');
  DeleteFile(AppDir + '\name_overrides.txt');
  DeleteFile(AppDir + '\launcher_exes.txt');
  DeleteFile(AppDir + '\launcher_imports.txt');
  DeleteFile(AppDir + '\installed_games.txt');
  DeleteFile(AppDir + '\local_game_dirs.txt');
  DeleteFile(AppDir + '\igdb_cache.txt');
  DeleteFile(AppDir + '\exe_cache.txt');
  DeleteFile(AppDir + '\game_metadata.txt');
  DeleteFile(AppDir + '\finished_games.json');
  DeleteFile(AppDir + '\profile.json');
  DeleteFile(AppDir + '\profile_avatar.png');
  DeleteFile(AppDir + '\profile_avatar.new.png');
  DeleteFile(AppDir + '\profile_banner.png');
  DeleteFile(AppDir + '\profile_banner.new.png');
  DeleteFile(AppDir + '\app_types.json');
  DeleteFile(AppDir + '\playtime_edits.txt');
  DeleteFile(AppDir + '\library_added.json');
  DeleteFile(AppDir + '\install_sizes.json');
  DeleteFile(AppDir + '\owned_igdb_ids.json');
  DeleteFile(AppDir + '\details_cache.json');
  DeleteFile(AppDir + '\vortex.log');

  { Steam: owned and family-shared games, one file per account. }
  DelTree(AppDir + '\steam_owned_cache*.json', False, True, False);
  DelTree(AppDir + '\steam_family_cache*.json', False, True, False);
  DeleteFile(AppDir + '\owned_steam_art.json');

  { Emulator settings, one file per platform, and the ROM copies Vortex made
    for A7800 and BigPEmu. genesis_roms is left: ares keeps a game's saves
    beside its ROM there (see source/genesis_emulators.h). }
  DelTree(AppDir + '\*_emulator.txt', False, True, False);
  DelTree(AppDir + '\*_emulators.txt', False, True, False);
  DeleteFile(AppDir + '\mednafen_fullscreen.cfg');
  DelTree(AppDir + '\atari7800_roms', True, True, True);
  DelTree(AppDir + '\atarijaguar_roms', True, True, True);

  { Epic: the owned-games cache and Legendary's raw logs. }
  DeleteFile(AppDir + '\epic_owned_cache.json');
  DelTree(AppDir + '\logs', True, True, True);

  { Background tracking (VortexTray.exe). }
  DeleteFile(AppDir + '\tray_watchlist.txt');
  DeleteFile(AppDir + '\tray_watchlist.txt.tmp');
  DeleteFile(AppDir + '\tray_sessions.txt');
  DeleteFile(AppDir + '\tray_sessions.txt.tmp');
  DeleteFile(AppDir + '\playtime_stats.txt.tmp');
  DeleteFile(AppDir + '\outside_games.txt');
  DeleteFile(AppDir + '\unassigned_sessions.txt');
end;

{ Generated bytecode, not user data -- Python rewrites it on every run. This is
  removed either way, so declining the prompt below does not leave __pycache__
  trees orphaned in the install folder. }
procedure DeleteGeneratedBytecode();
var
  AppDir: String;
begin
  AppDir := ExpandConstant('{app}');
  DelTree(AppDir + '\analytics\__pycache__', True, True, True);
  DelTree(AppDir + '\analytics\baselines\__pycache__', True, True, True);
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then
  begin
    DeleteGeneratedBytecode();

    { Default is No: playtime history cannot be reconstructed from anything
      else, so an unattended or mis-clicked uninstall must not destroy it. }
    if MsgBox('Also delete your Vortex data?' + #13#10 + #13#10 +
              'This removes downloaded artwork, your playtime history, ' +
              'game preferences, wishlist and saved API keys.' + #13#10 + #13#10 +
              'Choose No to keep them for a future reinstall.',
              mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
      DeleteUserData();

    { Legendary's folder: the Epic sign-in, and its record of the games
      Vortex installed. Separate, and No by default, because the games
      themselves stay on disk -- without the record a reinstall of Vortex
      no longer knows it manages them (they can be re-imported). }
    if DirExists(ExpandConstant('{userappdata}\VortexLauncher\legendary')) then
      if MsgBox('Also sign out of Epic Games and forget the Epic games Vortex installed?' + #13#10 + #13#10 +
                'The games stay on your disk either way. Choose No to keep the ' +
                'sign-in and let a future reinstall keep managing them.',
                mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
        DelTree(ExpandConstant('{userappdata}\VortexLauncher\legendary'), True, True, True);
  end;
end;
