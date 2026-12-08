#ifndef VORTEX_BRIDGE_H
#define VORTEX_BRIDGE_H

#include <QObject>
#include <QDateTime>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QSet>
#include <QSize>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QPointer>
#include <memory>
#include <mutex>
#include <filesystem>
#include <string>
#include <vector>

#include "switch_emulators.h"

namespace fs = std::filesystem;

// Internal game record — holds real paths needed for launching / uninstalling.
// Not exposed to QML directly; QML gets a QVariantMap built from this.
struct EpicGame;
class LibraryWatch;
namespace legendary { class Job; class ClipboardCodeWatcher; }

struct BridgeGame {
    std::string name;
    std::string source;      // "Steam", "Epic", "Local" or "Switch"
    int         appid    = 0;
    long long   igdb_id  = 0;
    fs::path    installDir;
    fs::path    gamePath;    // local exe path only (empty for Steam games)
    std::string scannedName; // the name pass 1 found, before any rename
    std::string customName;  // the user's own title, "" when not renamed
    bool        isEa     = false; // a Local game the EA app launches (read_ea_install)
    bool        isRiot   = false; // a Local game the Riot Client launches (read_riot_install)
    // source "Epic": the ids every Epic call takes (see epic_manager.h), and
    // whether Legendary manages the install rather than the Epic Games
    // Launcher -- which decides how it launches, updates and uninstalls.
    std::string epicAppName;
    std::string epicNamespace;
    std::string epicItemId;
    bool        epicViaLegendary = false;
    // Steam Family: the SteamID64 lending this install's licence (the
    // manifest's LastOwner, when it is not the signed-in account); 0 when the
    // game is the account's own.
    unsigned long long sharedBy = 0;
    // source "Switch": installDir and gamePath are both the ROM file, which is
    // what stands for the game wherever a folder would (switch_emulators.h).
    // The title id when the ROM names one, "" when it does not.
    std::string switchTitleId;
};

class VortexBridge : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList gameList    READ gameList    NOTIFY gameListChanged)
    Q_PROPERTY(QVariantList recommendationList READ recommendationList NOTIFY recommendationListChanged)
    Q_PROPERTY(bool         isLoading   READ isLoading   NOTIFY loadingChanged)
    Q_PROPERTY(bool         isRecommendationLoading READ isRecommendationLoading NOTIFY recommendationLoadingChanged)
    Q_PROPERTY(int          currentMood READ currentMood NOTIFY moodChanged)
    Q_PROPERTY(QString      recommendationStatus READ recommendationStatus NOTIFY recommendationStatusChanged)
    Q_PROPERTY(QVariantList localDirectories READ localDirectories NOTIFY localDirectoriesChanged)
    // Switch emulators set up for PLAY ({id, brand, version, exe, isDefault}),
    // and the ROM folders their own configs list ({path, from, deep}).
    Q_PROPERTY(QVariantList switchEmulators  READ switchEmulators  NOTIFY switchEmulatorsChanged)
    Q_PROPERTY(QVariantList switchRomFolders READ switchRomFolders NOTIFY switchEmulatorsChanged)
    Q_PROPERTY(bool         switchScanning   READ switchScanning   NOTIFY switchEmulatorsChanged)
    // Owned games the user hearted, and saved unowned games. Separate concepts:
    // a favourite is taste (and feeds the recommender), a wishlist entry is
    // intent to acquire (and deliberately does not).
    // Deliberately NOT notified by gameListChanged. The library grid binds to
    // gameList as a plain JS array, so that signal hands GridView a new array
    // and throws the scroll position away -- which is what sent the library
    // back to the top every time a game was hearted. Bulk paths still emit
    // both (refreshGameList); updatePreference() edits the one row in place
    // and emits this alone.
    Q_PROPERTY(QVariantList favoriteGames READ favoriteGames NOTIFY favoritesChanged)
    Q_PROPERTY(QVariantList wishlistGames READ wishlistGames NOTIFY wishlistChanged)
    // Everything ever played, whether or not it is still on the machine. Backed
    // by a ledger rather than by gameList, because the whole point is the games
    // that are no longer there -- see loadPlayedLedger().
    Q_PROPERTY(QVariantList playedGames READ playedGames NOTIFY playedGamesChanged)
    // Games the user took out of the launcher without uninstalling them. The
    // scan honours this list, so a removed game does not come back on the next
    // rescan; Settings lists them so one can be put back.
    Q_PROPERTY(QVariantList removedGames READ removedGames NOTIFY removedGamesChanged)
    // "Only well-known games" in Settings. Restricts the DISCOVER section to
    // titles that are popular, very well rated or newly released; the library
    // section is untouched, because owned rows carry no rating counts at all.
    Q_PROPERTY(bool         curatedOnly READ curatedOnly NOTIFY curatedOnlyChanged)
    // "Ignore games you've played" in Settings. Drops the played history from
    // the profile the three moods are ranked with, leaving the mood itself and
    // the hearted games. Neutral is excluded: it has no mood vector to fall
    // back on, so it would be left ranking on the quality term alone.
    Q_PROPERTY(bool         ignorePlayedGames READ ignorePlayedGames NOTIFY ignorePlayedGamesChanged)
    // "Ignore games you've liked", the counterpart. Drops the hearted games
    // from the same profile. A game that was played AND hearted counts as
    // played and survives this one; both settings together leave the mood
    // alone to rank with.
    Q_PROPERTY(bool         ignoreLikedGames READ ignoreLikedGames NOTIFY ignoreLikedGamesChanged)
    // The Settings platform picker: ids from analytics/platforms.json of the
    // non-PC platforms the user plays on, plus "__other__". Empty (the
    // default) is PC only, exactly as recommendations always were. Anything
    // ticked fills the "ON YOUR PLATFORMS" row, and the catalog download then
    // fetches every platform -- once, the first time, straight away.
    Q_PROPERTY(QStringList  enabledPlatforms READ enabledPlatforms NOTIFY enabledPlatformsChanged)
    // platforms.json as QML draws it: [{title, entries: [{id, label, short}]}],
    // with "Other platforms" as the last group's last entry.
    Q_PROPERTY(QVariantList platformGroups READ platformGroups NOTIFY platformGroupsChanged)
    // Checkbox id -> games on it in the catalog, from the last run's sidecar.
    // Empty until the catalog has been fetched with all platforms.
    Q_PROPERTY(QVariantMap  platformCounts READ platformCounts NOTIFY platformCountsChanged)
    // "Reserve Discover slots" in Settings: hold reservedDiscoverSlotCount of
    // Discover's twelve places for the ticked platforms. No effect while none
    // is ticked.
    Q_PROPERTY(bool         reserveDiscoverSlots READ reserveDiscoverSlots NOTIFY reserveDiscoverSlotsChanged)
    Q_PROPERTY(int          reservedDiscoverSlotCount READ reservedDiscoverSlotCount NOTIFY reservedDiscoverSlotCountChanged)
    // "Use Steam's own playtime" in Settings. Off, Vortex shows the total it
    // keeps itself: Steam's lifetime figure imported once when a game is first
    // seen, plus every session since, with idle time deducted. On, Steam games
    // fall back to Steam's live figure, which counts play outside the launcher
    // but can carry no idle breakdown -- so it is shown exactly as Steam
    // reports it, with nothing taken out.
    //
    // Display only. The import and the session tracking run either way, or
    // turning this off later would show a total missing everything that
    // happened while it was on.
    Q_PROPERTY(bool         useSteamPlaytime READ useSteamPlaytime NOTIFY useSteamPlaytimeChanged)

    // "Keep tracking in the system tray" in Settings > General. On, closing the
    // launcher exits it and starts VortexTray.exe, which watches the library in
    // the background and records sessions the same way the launcher does.
    Q_PROPERTY(bool         runInTray READ runInTray NOTIFY runInTrayChanged)
    // "Start with Windows", under it: the tray is started at sign-in through
    // the per-user Run key, so games played after a reboot are tracked without
    // the launcher being opened first. Only meaningful while runInTray is on.
    Q_PROPERTY(bool         startWithWindows READ startWithWindows NOTIFY startWithWindowsChanged)
    // Games the tray saw running after their launcher closed and could not
    // tie to one library game: [{exe, start, end, idle, duration, when,
    // candidates: [{key, name}]}]. The launcher asks about each one in turn.
    Q_PROPERTY(QVariantList unassignedSessions READ unassignedSessions NOTIFY unassignedSessionsChanged)

    // Whether a trailer on the details page starts with its sound off. The
    // player's own mute button still works either way; this is only where it
    // starts.
    Q_PROPERTY(bool         trailersStartMuted READ trailersStartMuted NOTIFY trailersStartMutedChanged)

    // The picture height Steam trailers play at, chosen in the player's
    // quality menu: 1080, 720, ... or 0 for Auto, which follows the measured
    // connection (see TrailerPlaylistServer). Persists across runs.
    Q_PROPERTY(int          trailerQuality READ trailerQuality NOTIFY trailerQualityChanged)

    // Size of the game cards on Library, Discover, Wishlist and Browse, as a
    // fraction of the original 240x360 cover. Clamped to [0.7, 1.2]: below
    // 0.7 the card's PLAY strip no longer fits across the cover.
    Q_PROPERTY(double       cardScale READ cardScale NOTIFY cardScaleChanged)

    // Whether the name and store mark under each Library, Favorites and Played
    // card are dropped, leaving the cover alone. On unless turned off.
    Q_PROPERTY(bool         hideCardTitles READ hideCardTitles NOTIFY hideCardTitlesChanged)
    // Whether Browse's Upcoming rail keeps only games enough people follow on
    // IGDB. On unless turned off; off lets the placeholder listings through.
    Q_PROPERTY(bool         upcomingHypedOnly READ upcomingHypedOnly NOTIFY upcomingHypedOnlyChanged)

    // ---- Owned Steam games that are not installed ------------------------
    // The Library's NOT INSTALLED toggle. Steam keeps no complete list of what
    // an account owns on disk, so these come from the Web API, read through the
    // store's API proxy by a Steam session signed in through SteamLogin.qml.
    //
    // ownedSteamGames holds only what is NOT installed, in the same row shape
    // as gameList plus notInstalled=true, so the grid can append it as is.
    Q_PROPERTY(bool         showUninstalled READ showUninstalled NOTIFY showUninstalledChanged)
    Q_PROPERTY(QVariantList ownedSteamGames READ ownedSteamGames NOTIFY ownedSteamGamesChanged)
    // Whether the account the Steam client is on has a live session here.
    // Sessions are kept per Steam account (m_steamSessions), so switching
    // accounts in Steam switches this, and switching back needs no sign-in.
    Q_PROPERTY(bool         steamSignedIn    READ steamSignedIn    NOTIFY steamAccountChanged)
    // The WebEngine profile SteamLogin.qml signs the client's account in with:
    // the one its session already lives in, or a new one named for it.
    Q_PROPERTY(QString      steamLoginProfileName READ steamLoginProfileName NOTIFY steamAccountChanged)
    // One line for the Library to show above the grid: why the list is empty
    // or stale. Empty when there is nothing to say.
    Q_PROPERTY(QString      steamOwnedStatus READ steamOwnedStatus NOTIFY steamAccountChanged)

    // ---- Scan progress ---------------------------------------------------
    // The library scan used to hide behind a full-screen modal overlay with an
    // indeterminate spinner, so a cold-cache machine looked hung for as long as
    // it took to resolve every title and download every cover. These drive a
    // small non-blocking indicator instead, and the app stays usable.
    Q_PROPERTY(bool    scanActive READ scanActive NOTIFY scanProgressChanged)
    Q_PROPERTY(QString scanPhase  READ scanPhase  NOTIFY scanProgressChanged)
    Q_PROPERTY(int     scanDone   READ scanDone   NOTIFY scanProgressChanged)
    Q_PROPERTY(int     scanTotal  READ scanTotal  NOTIFY scanProgressChanged)

    // Bumped when artwork or metadata for an already-published game lands.
    //
    // The library grid's model is a plain JS array; re-emitting gameListChanged
    // for each downloaded cover would hand GridView a NEW array every time,
    // rebuilding every delegate and throwing away scroll position and
    // controller focus. Instead the maps inside m_gameList are mutated in place
    // and this counter changes, so only the bindings that mention it
    // re-evaluate. See gameDetailsFor().
    Q_PROPERTY(int     artRevision READ artRevision NOTIFY artRevisionChanged)

    // ---- Discovery catalog download --------------------------------------
    // Discover needs a one-time ~5,700-game fetch from IGDB. It runs for
    // minutes, so it reports a running count rather than a bare busy flag --
    // the total is not knowable in advance.
    Q_PROPERTY(QString catalogPhase   READ catalogPhase   NOTIFY catalogProgressChanged)
    Q_PROPERTY(int     catalogFetched READ catalogFetched NOTIFY catalogProgressChanged)
    Q_PROPERTY(bool    catalogRefreshing READ isCatalogRefreshing NOTIFY catalogRefreshingChanged)
    // For the Settings "Refresh catalog" row: days since the last download
    // (-1 = unknown or none), and whether one has ever held the full pool.
    Q_PROPERTY(double  catalogAgeDays     READ catalogAgeDays     NOTIFY catalogInfoChanged)
    Q_PROPERTY(bool    fullCatalogFetched READ fullCatalogFetched NOTIFY catalogInfoChanged)

    // One sentence naming what is actually broken, or empty when nothing is.
    // Rendered on the Recommendations header because that line is always
    // visible, unlike the sections beneath it.
    Q_PROPERTY(QString authBlocker READ authBlocker NOTIFY credentialsChanged)

    // ---- Browse ----------------------------------------------------------
    // Free search over the whole IGDB catalog, not just the ~5,700 titles the
    // recommender downloaded. Results are covers and a few facts; the details
    // page asks for everything else when it opens, and Steam's reviews after
    // that once IGDB has said which Steam app the game is.
    Q_PROPERTY(QVariantList browseResults   READ browseResults   NOTIFY browseResultsChanged)
    Q_PROPERTY(bool         browseSearching READ browseSearching NOTIFY browseResultsChanged)
    // Why the result list is empty, or "" when it is not (or nothing was asked).
    Q_PROPERTY(QString      browseStatus    READ browseStatus    NOTIFY browseResultsChanged)
    Q_PROPERTY(QVariantMap  browseDetails        READ browseDetails        NOTIFY browseDetailsChanged)
    Q_PROPERTY(bool         browseDetailsLoading READ browseDetailsLoading NOTIFY browseDetailsChanged)
    Q_PROPERTY(QVariantMap  browseReviews        READ browseReviews        NOTIFY browseReviewsChanged)
    Q_PROPERTY(bool         browseReviewsLoading READ browseReviewsLoading NOTIFY browseReviewsChanged)
    // Steam's trailers for the open page, as {name, thumb, url} rows with an
    // HLS stream in url. Looked up by the page's Steam app id, else by an
    // exact name match in Steam's store search; empty when Steam has none,
    // and the page falls back to IGDB's YouTube videos in browseDetails.
    Q_PROPERTY(QVariantList browseTrailers       READ browseTrailers       NOTIFY browseTrailersChanged)
    // True while Steam is still being asked, so the page holds the YouTube
    // fallback back rather than showing it only to swap it out.
    Q_PROPERTY(bool         browseTrailersLoading READ browseTrailersLoading NOTIFY browseTrailersChanged)
    // What the tab shows before anything is typed: recent releases, newest
    // first, in the same row shape as browseResults.
    Q_PROPERTY(QVariantList browseNewReleases        READ browseNewReleases        NOTIFY browseNewReleasesChanged)
    Q_PROPERTY(bool         browseNewReleasesLoading READ browseNewReleasesLoading NOTIFY browseNewReleasesChanged)
    Q_PROPERTY(QString      browseNewReleasesStatus  READ browseNewReleasesStatus  NOTIFY browseNewReleasesChanged)
    // Below them: games still to come out, soonest first, in the same shape.
    Q_PROPERTY(QVariantList browseUpcoming        READ browseUpcoming        NOTIFY browseUpcomingChanged)
    Q_PROPERTY(bool         browseUpcomingLoading READ browseUpcomingLoading NOTIFY browseUpcomingChanged)
    Q_PROPERTY(QString      browseUpcomingStatus  READ browseUpcomingStatus  NOTIFY browseUpcomingChanged)

    // Where each game is, by name, for the Play button: launching from the
    // press until the game is up, running until it exits. runningGames is
    // every library game that is running, however it was started.
    // playRunningGames is only those started with PLAY, for what must not
    // follow an app that is up all day (Wallpaper Engine): the edit locks and
    // BackgroundTrim.
    Q_PROPERTY(QStringList launchingGames READ launchingGames NOTIFY launchStateChanged)
    Q_PROPERTY(QStringList runningGames   READ runningGames   NOTIFY launchStateChanged)
    Q_PROPERTY(QStringList playRunningGames READ playRunningGames NOTIFY launchStateChanged)

    // Steam installs under way, keyed by appid as a string (QML map keys are
    // strings): { state, percent, done, total, bytesPerSecond, secondsLeft }.
    // state is "starting", "paused", "downloading" or "done". Drives the sweep
    // over a card; an appid that is not in here is not installing.
    Q_PROPERTY(QVariantMap steamInstalls READ steamInstalls NOTIFY steamInstallsChanged)

    // ---- Epic Games Store (vortex_bridge_epic.cpp) ------------------------
    // Installed Epic games are ordinary gameList rows with source "Epic".
    // These are the rest: what the account owns that is not installed (the
    // NOT INSTALLED toggle, same row shape as ownedSteamGames), the signed-in
    // state, and installs/updates under way through Legendary, keyed by app
    // name: { state, percent, done, total, bytesPerSecond, secondsLeft, kind }
    // with state "starting", "downloading", "paused" or "done".
    Q_PROPERTY(QVariantList ownedEpicGames READ ownedEpicGames NOTIFY ownedEpicGamesChanged)
    Q_PROPERTY(bool         epicSignedIn   READ epicSignedIn   NOTIFY epicAccountChanged)
    Q_PROPERTY(QString      epicAccount    READ epicAccount    NOTIFY epicAccountChanged)
    // Why the owned Epic list is missing or stale, "" when it is fine.
    Q_PROPERTY(QString      epicOwnedStatus READ epicOwnedStatus NOTIFY epicAccountChanged)
    // Legendary is bundled: sign-in, installs and updates can work at all.
    Q_PROPERTY(bool         legendaryAvailable READ legendaryAvailable CONSTANT)
    Q_PROPERTY(QVariantMap  epicInstalls   READ epicInstalls   NOTIFY epicInstallsChanged)
    // App name -> available version, for installed games with an update.
    Q_PROPERTY(QVariantMap  epicUpdates    READ epicUpdates    NOTIFY epicUpdatesChanged)
    // Games the Epic Games Launcher installed that Legendary could take over
    // ({appName, name}): offered once signed in, so they update and uninstall
    // from Vortex too.
    Q_PROPERTY(QVariantList epicImportable READ epicImportable NOTIFY epicImportableChanged)

    // Steam Family members as SteamID64 (string) -> persona name, "" when the
    // name lookup failed. Rows that are family shared carry familyShared and
    // sharedById; the card's FAMILY pill and the "Shared by" line read the
    // name from here, so it fills in once the family fetch lands.
    Q_PROPERTY(QVariantMap familyMembers READ familyMembers NOTIFY familyChanged)

    // Windows' "Animation effects" (Settings > Accessibility > Visual effects)
    // is off. Read once at startup; decorative motion, such as the install
    // sweep, stays still while it is set.
    Q_PROPERTY(bool reduceMotion READ reduceMotion CONSTANT)

public:
    explicit VortexBridge(QObject *parent = nullptr);

    QVariantList gameList()    const { return m_gameList;    }
    QVariantMap  steamInstalls() const { return m_steamInstalls; }
    QVariantList ownedEpicGames() const { return m_ownedEpicGames; }
    bool         epicSignedIn()   const { return m_epicSignedIn; }
    QString      epicAccount()    const { return m_epicAccount; }
    QString      epicOwnedStatus() const;
    bool         legendaryAvailable() const;
    QVariantMap  epicInstalls()   const { return m_epicInstalls; }
    QVariantMap  epicUpdates()    const { return m_epicUpdates; }
    QVariantList epicImportable() const { return m_epicImportable; }
    QVariantMap  familyMembers() const { return m_familyMembers; }
    QStringList  launchingGames() const { return currentNames(m_launchingGames); }
    QStringList  runningGames()   const;
    QStringList  playRunningGames() const { return currentNames(m_playRunning); }
    QVariantList recommendationList() const { return m_recommendationList; }
    QVariantList favoriteGames() const;
    // The saved entries only. m_wishlist also holds rows whose entry has been
    // taken off the list -- see toggleWishlist() -- which this filters out.
    QVariantList wishlistGames() const;
    QVariantList playedGames() const;
    QVariantList removedGames() const { return m_removed; }
    bool         isLoading()   const { return m_isLoading;   }
    bool         isRecommendationLoading() const { return m_isRecommendationLoading; }
    int          currentMood() const { return m_currentMood; }
    bool         curatedOnly() const { return m_curatedOnly; }
    bool         ignorePlayedGames() const { return m_ignorePlayedGames; }
    bool         ignoreLikedGames() const { return m_ignoreLikedGames; }
    QStringList  enabledPlatforms() const { return m_enabledPlatforms; }
    QVariantList platformGroups() const { return m_platformGroups; }
    QVariantMap  platformCounts() const { return m_platformCounts; }
    bool         reserveDiscoverSlots() const { return m_reserveDiscoverSlots; }
    int          reservedDiscoverSlotCount() const { return m_reservedDiscoverSlotCount; }
    // Any platform ticked: the catalog has to carry every platform.
    bool         includeAllPlatforms() const { return !m_enabledPlatforms.isEmpty(); }
    bool         useSteamPlaytime() const { return m_useSteamPlaytime; }
    bool         runInTray() const { return m_runInTray; }
    bool         startWithWindows() const { return m_startWithWindows; }
    QVariantList unassignedSessions() const { return m_unassignedSessions; }
    bool         trailersStartMuted() const { return m_trailersStartMuted; }
    int          trailerQuality()     const { return m_trailerQuality; }
    double       cardScale() const { return m_cardScale; }
    bool         hideCardTitles() const { return m_hideCardTitles; }
    bool         upcomingHypedOnly() const { return m_upcomingHypedOnly; }
    bool         showUninstalled() const { return m_showUninstalled; }
    QVariantList ownedSteamGames() const { return m_ownedSteamGames; }
    bool         reduceMotion() const;
    bool         steamSignedIn()   const;
    QString      steamLoginProfileName() const;
    QString      steamOwnedStatus() const;
    QString      recommendationStatus() const { return m_recommendationStatus; }

    bool         scanActive() const { return m_scanActive; }
    QString      scanPhase()  const { return m_scanPhase;  }
    int          scanDone()   const { return m_scanDone;   }
    int          scanTotal()  const { return m_scanTotal;  }
    int          artRevision() const { return m_artRevision; }
    QString      catalogPhase()   const { return m_catalogPhase; }
    int          catalogFetched() const { return m_catalogFetched; }
    double       catalogAgeDays() const { return m_catalogAgeDays; }
    bool         fullCatalogFetched() const { return m_fullCatalogFetched; }
    QString      authBlocker() const;
    QVariantList browseResults()   const { return m_browseResults; }
    bool         browseSearching() const { return m_browseSearching; }
    QString      browseStatus()    const { return m_browseStatus; }
    QVariantMap  browseDetails()        const { return m_browseDetails; }
    bool         browseDetailsLoading() const { return m_browseDetailsLoading; }
    QVariantMap  browseReviews()        const { return m_browseReviews; }
    bool         browseReviewsLoading() const { return m_browseReviewsLoading; }
    QVariantList browseTrailers()       const { return m_browseTrailers; }
    bool         browseTrailersLoading() const { return m_browseTrailersLoading; }
    QVariantList browseNewReleases()        const { return m_browseNewReleases; }
    bool         browseNewReleasesLoading() const { return m_browseNewReleasesLoading; }
    QString      browseNewReleasesStatus()  const { return m_browseNewReleasesStatus; }
    QVariantList browseUpcoming()        const { return m_browseUpcoming; }
    bool         browseUpcomingLoading() const { return m_browseUpcomingLoading; }
    QString      browseUpcomingStatus()  const { return m_browseUpcomingStatus; }

    // The current map for one game by name, including artwork and metadata
    // that landed after the list was published. Reference artRevision in the
    // same binding to make QML re-read it as results arrive.
    Q_INVOKABLE QVariantMap gameDetailsFor(QString name) const;

    // Same, but keyed on the install directory instead of the title.
    //
    // The name is NOT a stable identity: pass 1 publishes local games under
    // their folder name and pass 2 replaces it with the canonical IGDB title,
    // so a delegate holding the pass-1 snapshot asks gameDetailsFor() for a
    // name the live row no longer has and gets nothing back -- which is why a
    // game whose folder disagrees with its IGDB title showed NO ART forever.
    // installDir is fixed at scan time and survives the rename.
    Q_INVOKABLE QVariantMap gameDetailsForInstallDir(QString installDir) const;

    // The cover an owned, not-installed Steam card should show now, or "" for
    // the row's own. Reference artRevision in the same binding: a replacement
    // lands after the list was published, and is not republished with it.
    Q_INVOKABLE QString ownedSteamCover(int appId) const;
    // The card's cover failed to load. Steps it down the chain -- Steam's
    // library_600x900.jpg, SteamGridDB's grid for the appid, Steam's
    // header.jpg -- one link per call.
    Q_INVOKABLE void ownedSteamCoverFailed(int appId, QString url);

    // An unowned game's cached live art URL would not load. Checked with a
    // HEAD; only a definitive miss (the CDN says it is gone) evicts it from
    // live_artwork.json and asks SteamGridDB again. Everything else -- a URL
    // that is not ours, offline, a decode hiccup -- leaves the cache alone.
    Q_INVOKABLE void liveArtFailed(QString name, QString url);

    // The Image.sourceSize that decodes `source` no larger than a width x height
    // box (logical pixels, at dpr) needs: covering the box when `crop`, fitting
    // inside it otherwise. SteamGridDB art under Images/ runs to 3840x1240
    // heroes and 8000-pixel logos, tens of MB each once decoded, drawn a few
    // hundred pixels across.
    //
    // Never upscales. Qt scales to sourceSize in both directions under the
    // PreserveAspect fill modes, so a fixed box would blow a 540x720 portrait
    // up past the banner's width; reading the file's real size first is what
    // keeps a small image at its own size. Only local files are measured, from
    // the header alone -- a remote URL, or a file that cannot be read, answers
    // (-1, -1), which Image takes as its natural size.
    Q_INVOKABLE QSize decodeSize(QString source, qreal width, qreal height,
                                 bool crop, qreal dpr) const;

    // Configured local game folders, as plain path strings for the settings panel.
    QVariantList localDirectories() const;
    QVariantList switchEmulators() const;
    QVariantList switchRomFolders() const;
    bool         switchScanning() const { return m_switchScanning; }

    // Looks through a folder (and four levels below it) for Switch emulators,
    // keeping the newest of each, off the UI thread. Answers through
    // switchScanFinished(), then rescans the library.
    Q_INVOKABLE void    scanSwitchEmulators(QString folderUrl);
    // One emulator picked by hand. Returns "" when added, else why not.
    Q_INVOKABLE QString addSwitchEmulator(QString exeUrl);
    Q_INVOKABLE void    removeSwitchEmulator(QString id);
    Q_INVOKABLE void    setDefaultSwitchEmulator(QString id);
    // The emulator one Switch game (by its installDir, the ROM) starts in;
    // "" goes back to the default.
    Q_INVOKABLE void    setGameSwitchEmulator(QString installDir, QString id);
    // That game's own choice, "" when it follows the default.
    Q_INVOKABLE QString gameSwitchEmulator(QString installDir) const;

    // Called by the QML mood picker on startup; triggers a full scan.
    Q_INVOKABLE void   initialize(int mood);

    // Changes the mood after startup, from the settings panel. Re-ranks only:
    // the installed set has not changed, so rescanning the disk here would cost
    // seconds for a result identical to what is already loaded.
    Q_INVOKABLE void   setMood(int mood);

    // Toggles the "only well-known games" filter from the settings panel.
    // Persists to settings.json and re-ranks; like setMood() it does not
    // rescan the disk, since the installed set has not changed.
    Q_INVOKABLE void   setCuratedOnly(bool enabled);

    // Toggles "ignore games you've played" from the settings panel. Same
    // contract as setCuratedOnly(): persist, notify, re-rank, no rescan.
    Q_INVOKABLE void   setIgnorePlayedGames(bool enabled);

    // Toggles "ignore games you've liked". Same contract again.
    Q_INVOKABLE void   setIgnoreLikedGames(bool enabled);

    // The platform picker. Same contract as setCuratedOnly(), plus ticking the
    // first platform clears the auto-fetch retry window so a PC-only catalog is
    // replaced straight away rather than up to six hours later. Unknown ids are
    // dropped, so a stale QML list cannot persist nonsense.
    Q_INVOKABLE void   setPlatformEnabled(const QString &id, bool enabled);
    Q_INVOKABLE void   setEnabledPlatforms(const QStringList &ids);
    Q_INVOKABLE void   setReserveDiscoverSlots(bool enabled);
    Q_INVOKABLE void   setReservedDiscoverSlotCount(int count);

    // Switches where Steam games' playtime is read from. Persists and rebuilds
    // the list; unlike the three above it does not re-rank, because it changes
    // which number is displayed, not what the recommender was given.
    Q_INVOKABLE void   setUseSteamPlaytime(bool enabled);

    // Persists the tray toggle and writes the watch list the tray reads.
    // Turning it off also takes the tray out of the Run key.
    Q_INVOKABLE void   setRunInTray(bool enabled);
    // Adds or removes VortexTray.exe in HKCU\...\CurrentVersion\Run.
    Q_INVOKABLE void   setStartWithWindows(bool enabled);
    // Settles unassignedSessions[index]: records it under the candidate with
    // this key, or with an empty key drops it as none of them.
    Q_INVOKABLE void   assignSession(int index, QString key);

    // Persists the "start trailers muted" toggle. Display only.
    Q_INVOKABLE void   setTrailersStartMuted(bool enabled);

    // Persists the trailer quality (0 for Auto) and hands it to the trailer
    // server. The playing trailer keeps its quality until it next reloads,
    // so the player reloads it in place (trailerSeek) after calling this.
    Q_INVOKABLE void   setTrailerQuality(int height);

    // Persists the game card size. Display only. The settings slider previews
    // in QML while it is held and calls this once, on release.
    Q_INVOKABLE void   setCardScale(double scale);

    // Persists the "hide game names" toggle. Display only.
    Q_INVOKABLE void   setHideCardTitles(bool enabled);

    // Persists the Upcoming rail's hype filter and refetches the rail.
    Q_INVOKABLE void   setUpcomingHypedOnly(bool enabled);

    // Persists the Library's NOT INSTALLED toggle. Turning it on asks for a
    // fresh owned-games list when signed in to Steam.
    Q_INVOKABLE void   setShowUninstalled(bool enabled);

    // What SteamLogin.qml read from the store session in `profile`: the
    // SteamID64 it is signed in as ("" when it is signed out or expired), and
    // `data` = { owned: { ok, games | error }, family: { ok, inGroup, apps |
    // error } }, read through the store's own API proxy with the session's
    // cookies. No token crosses into C++.
    Q_INVOKABLE void   setSteamPageResult(QString steamId, QVariantMap data, QObject *profile);

    // Forgets the session of the account the Steam client is on: clears the
    // cookies of `profile` (its WebEngineProfile), its entry and its cached
    // owned list. Other accounts' sessions stay.
    Q_INVOKABLE void   signOutSteam(QObject *profile);

    // A line from SteamLogin.qml for vortex.log (hosts only, never cookies or tokens).
    Q_INVOKABLE void   logSteam(QString message);

    // Opens Steam's install dialog for an owned game, then follows the
    // download once the player confirms there, and rescans when it is done.
    Q_INVOKABLE void   installSteamGame(int appid);

    // The launcher's own drive picker. Asks for Steam's libraries off the UI
    // thread -- reaching the client can take a moment -- and answers through
    // steamLibrariesReady(). clientRoute says whether an install will go
    // straight in without Steam's dialog.
    Q_INVOKABLE void   requestSteamLibraries();

    // Installs into the library Steam numbers `folderIndex`, through the
    // running client with no Steam window, and follows the download.
    Q_INVOKABLE void   installSteamGameTo(int appid, int folderIndex);

    // Stops a download that has not finished and deletes its files, with no
    // Steam window. The card's overlay goes at once; the rest runs off the UI
    // thread and is logged under [SteamInstall].
    Q_INVOKABLE void   cancelSteamInstall(int appid);

    // Pauses a download, keeping what it has fetched, or resumes it from
    // there. The card's button flips at once; Steam is told off the UI thread.
    Q_INVOKABLE void   pauseSteamInstall(int appid);
    Q_INVOKABLE void   resumeSteamInstall(int appid);

    // ---- Epic (vortex_bridge_epic.cpp) -------------------------------------
    // One line in vortex.log from the UI side: popup states, button presses.
    // category is an Epic one ("EpicAuth", "EpicInstall" ...).
    Q_INVOKABLE void   logEpic(QString category, QString message);
    // The authorizationCode EpicLogin.qml read from Epic's redirect page, or
    // "" when the popup's session had none (signed out, expired). Handed to
    // `legendary auth --code` off the UI thread; never logged.
    Q_INVOKABLE void   setEpicAuthCode(QString code);
    // While on, a code Epic's redirect page put on the clipboard -- the page
    // copied whole, or just the code -- signs in by itself, then the
    // clipboard is cleared of it. Only while EpicLogin.qml waits for the
    // browser; only changes after it was switched on count.
    Q_INVOKABLE void   watchClipboardForEpicCode(bool on);
    // Signs out: Legendary forgets its session, the popup profile's cookies
    // go, and the owned list is cleared.
    Q_INVOKABLE void   signOutEpic(QObject *profile);
    // Fetches the owned list again when signed in; at most every ten minutes
    // unless force.
    Q_INVOKABLE void   requestOwnedEpicRefresh(bool force = false);
    // Drives Epic games can go on, for InstallPicker; answers epicDrivesReady.
    Q_INVOKABLE void   requestEpicDrives();
    // Installs an owned game into basePath (a "<drive>:/Epic Games" folder)
    // through Legendary, following its progress in epicInstalls.
    Q_INVOKABLE void   installEpicGameTo(QString appName, QString basePath);
    // The Epic Games Launcher's own install dialog, for when Legendary is not
    // bundled or the game is one only the launcher can install.
    Q_INVOKABLE void   installEpicGameViaLauncher(QString appName);
    Q_INVOKABLE void   pauseEpicInstall(QString appName);
    Q_INVOKABLE void   resumeEpicInstall(QString appName);
    // Stops the download and deletes what it had written.
    Q_INVOKABLE void   cancelEpicInstall(QString appName);
    Q_INVOKABLE void   updateEpicGame(QString appName);
    // legendary import for every game in epicImportable.
    Q_INVOKABLE void   importEpicLauncherGames();
    // The game's store page, in the Epic launcher or on the web.
    Q_INVOKABLE void   openEpicStorePage(QString appName);

    // Where to play a Steam trailer from to land at positionMs -- {url,
    // offsetMs, durationMs} -- since the player cannot seek one in place (see
    // trailer_playlist_server.h). Empty for any other URL; the player then
    // seeks as usual.
    Q_INVOKABLE QVariantMap trailerSeek(QString url, qint64 positionMs) const;

    // The qualities a Steam trailer comes in, for the player's menu:
    // {heights, playing}, heights tallest first and empty for any other URL
    // or before the stream has been read; playing is the height now served.
    Q_INVOKABLE QVariantMap trailerQualities(QString url) const;

    // The page YouTubePlayer.qml plays a YouTube trailer in, served from
    // loopback by the trailer server (see TrailerPlaylistServer::
    // youtubePageUrl). Empty when the server cannot listen.
    Q_INVOKABLE QString youtubePageUrl();

    // Full scan: Steam + local dirs + SteamGridDB artwork. Runs on a background thread.
    Q_INVOKABLE void   loadGames();

    // Lightweight refresh: rebuilds QVariantList from the cached m_internalGames
    // without re-scanning or hitting the network. Safe to call on main thread.
    Q_INVOKABLE void   refreshGameList();
    Q_INVOKABLE void   loadRecommendations();

    Q_INVOKABLE double updatePreference(QString name, double score);

    // Clears every favourite in one go, for a fresh recommendation profile.
    // Returns how many were removed so the UI can report it. Unlike
    // updatePreference() this does reload the recommendations: a deliberate
    // "start over" is exactly the case where leaving the taste-derived list on
    // screen would contradict what was asked for.
    Q_INVOKABLE int    resetPreferences();
    // Takes the origin explicitly rather than defaulting it: Q_INVOKABLE default
    // parameters are unreliable across moc versions.
    Q_INVOKABLE void   launchGameFrom(QString name, QString origin);
    // Closes a running game, however it was started: asks its windows to
    // close, then terminates what is left a few seconds later. Whoever is
    // timing it sees it exit and records the session as usual.
    Q_INVOKABLE void   quitGame(QString name);
    Q_INVOKABLE void   logRecommendationClick(QString name, int rank);
    Q_INVOKABLE void   uninstallGame(QString name);

    // Hides a game from the launcher WITHOUT touching its files -- the counter
    // part to uninstallGame(), for a title that is installed and staying that
    // way but has no business being in the library. installDir is passed
    // alongside the name because it is the only identity that survives pass 2
    // renaming a local game (see gameDetailsForInstallDir).
    Q_INVOKABLE void   removeFromLibrary(QString name, QString installDir);

    // Opens a game's install folder in Explorer. False if the folder is gone.
    Q_INVOKABLE bool   openInstallFolder(QString path);

    // How much an install folder holds, in bytes: the sum of its files' sizes,
    // as Explorer's "Size" reports it. Returns this session's last answer for
    // the folder at once (-1 when there is none) and starts a fresh walk off
    // the UI thread, which answers through installSizeReady() -- a game that
    // updated since the last look gets its new figure without a restart.
    Q_INVOKABLE double requestInstallSize(QString installDir);

    // Points a local game at a different .exe and records it in exe_cache.txt
    // so the choice survives rescans. Returns the new path, "" if refused.
    Q_INVOKABLE QString setGameExecutable(QString installDir, QString exeUrl);

    // Gives an owned game the user's own title, recorded in name_overrides.txt
    // so it survives rescans, and makes it the name IGDB and SteamGridDB are
    // searched by from then on. An empty name puts the scanned one back.
    // Refused (false) while a scan is running.
    Q_INVOKABLE bool   renameGame(QString installDir, QString newName);

    // Sets an owned game's playtime by hand, for play Vortex never saw. Only
    // the imported baseline moves, so the result can never fall below the time
    // Vortex recorded -- read the row back to see whether it clamped. Re-syncs
    // the analytics database and re-ranks recommendations in the background.
    // Refused (false) while a scan or rename is running, while the game is
    // running, and for a Steam game showing Steam's own figure.
    Q_INVOKABLE bool   setPlaytime(QString installDir, int hours, int minutes);

    // Puts one back. Needs a full rescan: the game is gone from
    // m_internalGames, and only the scan can rebuild it from the disk.
    Q_INVOKABLE void   restoreToLibrary(QString name);
    // Returns true only when a new directory was actually stored, so the UI can
    // tell "added" apart from "already in the list".
    Q_INVOKABLE bool   addLocalGameDirectory(QString folderUrl);

    // Drops a configured folder and deletes the artwork of every game that lived
    // only there. Reports the outcome through directoryRemoved().
    Q_INVOKABLE void   removeLocalGameDirectory(QString folderPath);
    Q_INVOKABLE void   refreshLocalDirectories();
    Q_INVOKABLE void   logGameClick(QString name, QString genres, QString tags);

    // Wishlist. Entries store a metadata snapshot rather than just a name:
    // wishlisted games are unowned, so they are absent from gameList and there
    // would otherwise be nothing to render the card or details page from. It
    // also means the tab still works with Postgres down and no network.
    Q_INVOKABLE bool   toggleWishlist(QString name);
    Q_INVOKABLE bool   isWishlisted(QString name) const;

    // Called when a details page opens on an unowned game: moves its live-art
    // lookup to the front of the queue, so the page's banner and logo URLs are
    // the next answer. No-op for owned games, which already have SteamGridDB
    // art under Images/, and for games whose URLs are already cached.
    Q_INVOKABLE void   ensureArtwork(QString name);

    // Developer, genres, rating and time-to-beat for one unowned pick, on the
    // same lazy terms as ensureArtwork(). A row copied out of a live list
    // already carries them and this no-ops; the case it exists for is a
    // favourite that outlived every list and has only a name to go on.
    Q_INVOKABLE void   ensureMetadata(QString name);

    // ---- Browse ----------------------------------------------------------
    // Runs one IGDB search off the UI thread. A newer call supersedes an older
    // one still in flight, whose answer is then dropped -- typing fast must
    // never leave the results of an earlier prefix on screen.
    Q_INVOKABLE void   searchCatalog(QString query);
    Q_INVOKABLE void   clearBrowse();
    // Fetches recent releases for the empty search box. Cheap to call often:
    // it does nothing while a fetch is running or within an hour of a good one.
    Q_INVOKABLE void   loadNewReleases();
    // The same for the games still to come out, on the same terms.
    Q_INVOKABLE void   loadUpcoming();

    // Everything the Browse details page shows for one IGDB id, then Steam's
    // reviews for it when IGDB knows its Steam app. Also keeps a snapshot of
    // the game, so wishlisting, hearting or marking it played from that page
    // stores full metadata rather than a bare name.
    Q_INVOKABLE void   loadBrowseDetails(qlonglong igdbId);
    // The same page for a recommendation, which knows only its name. The row
    // seeds the page at once; the IGDB id is resolved from the library, the
    // offline cache or a lookup, and the full answer replaces the seed when it
    // lands. A name IGDB has no answer for keeps the seed.
    Q_INVOKABLE void   loadBrowseDetailsForGame(QString name);

    // Whether preferences.json holds a heart for exactly this name.
    Q_INVOKABLE bool   isFavorite(QString name) const;

    // "Add to Played", for a game played somewhere Vortex never saw. Adds a
    // manual row to the played ledger, or takes one back off; a game with
    // real recorded playtime cannot be un-played, and returns false.
    // Exported to manual_played.txt so the recommender counts it as played.
    Q_INVOKABLE bool   togglePlayed(QString name);

    // "tracked" (real playtime), "manual" (added by hand), or "none".
    Q_INVOKABLE QString playedState(QString name) const;

    // ---- First-run credentials -------------------------------------------
    // Vortex runs with no credentials at all: the Steam library, playtime and
    // the local recommender never needed them. These only gate artwork
    // (SteamGridDB) and the Discover catalog (IGDB), so the wizard that calls
    // them is skippable by design and reachable again from Settings.

    // True when both IGDB values and the SteamGridDB key are present, i.e. the
    // wizard has nothing left to ask for. Drives whether it is shown at all.
    Q_INVOKABLE bool   hasCredentials() const;

    // Reports which individual keys are set, so Settings can show the state of
    // each rather than one all-or-nothing flag.
    Q_INVOKABLE QVariantMap credentialStatus() const;

    // Writes analytics/.env and re-reads it in place (see reload_secrets in
    // secrets.h -- without that the new keys do nothing until a restart).
    // Empty arguments leave the corresponding existing value untouched, so
    // Settings can update one key without clearing the others.
    Q_INVOKABLE bool   saveCredentials(QString igdbClientId,
                                       QString igdbClientSecret,
                                       QString steamGridDbKey);

    // Runs igdb_catalog.py --refresh in the background. Several minutes on a
    // full fetch, hence the signals rather than a blocking return.
    // Checks the entered keys against the live providers and reports through
    // credentialsValidated(). Does not block saving -- an offline machine must
    // still be able to store a key the user knows is good.
    Q_INVOKABLE void   validateCredentials(QString igdbClientId,
                                           QString igdbClientSecret,
                                           QString steamGridDbKey);

    Q_INVOKABLE void   refreshCatalog();
    Q_INVOKABLE bool   isCatalogRefreshing() const { return m_catalogRefreshing; }

signals:
    void launchStateChanged();
    void wishlistChanged();
    void playedGamesChanged();
    void removedGamesChanged();
    void gameListChanged();
    void favoritesChanged();
    void recommendationListChanged();
    void loadingChanged();
    void recommendationLoadingChanged();
    void moodChanged();
    void curatedOnlyChanged();
    void ignorePlayedGamesChanged();
    void ignoreLikedGamesChanged();
    void enabledPlatformsChanged();
    void platformGroupsChanged();
    void platformCountsChanged();
    void reserveDiscoverSlotsChanged();
    void reservedDiscoverSlotCountChanged();
    void useSteamPlaytimeChanged();
    void runInTrayChanged();
    void startWithWindowsChanged();
    void unassignedSessionsChanged();
    void trailersStartMutedChanged();
    void trailerQualityChanged();
    void cardScaleChanged();
    void hideCardTitlesChanged();
    void upcomingHypedOnlyChanged();
    void showUninstalledChanged();
    void ownedSteamGamesChanged();
    void steamAccountChanged();
    // Asks SteamLogin.qml to read the library through the session in the
    // WebEngine profile `profileName`; it answers through setSteamPageResult().
    void steamTokenWanted(QString profileName);
    void recommendationStatusChanged();
    void localDirectoriesChanged();
    void switchEmulatorsChanged();
    void switchScanFinished(QString message);
    // PLAY on a Switch game with no emulator to start it in.
    void switchEmulatorMissing(QString name);
    void directoryRemoved(QString folder, int gamesRemoved, int artworkDeleted);
    void credentialsChanged();
    // Per-key outcome of validateCredentials(): igdbOk, igdbDetail,
    // sgdbOk, sgdbDetail, and the *Rejected flags separating "refused" from
    // "could not reach".
    void credentialsValidated(QVariantMap result);
    void scanProgressChanged();
    void artRevisionChanged();
    // One owned row was rewritten in place (a rename, and again once its new
    // art and metadata land). The grid follows through artRevision; this is
    // for a details page, which holds a copy of the row.
    void gameRowChanged(QString installDir);
    void catalogRefreshingChanged();
    void catalogInfoChanged();
    void catalogProgressChanged();
    // ok=false carries the script's stderr in `details`; the wizard shows it
    // rather than a generic failure, because the usual cause is a mistyped
    // client secret and the message says so.
    void catalogRefreshFinished(bool ok, QString details);
    void browseResultsChanged();
    void browseDetailsChanged();
    void browseReviewsChanged();
    void browseTrailersChanged();
    void browseNewReleasesChanged();
    void browseUpcomingChanged();
    void steamInstallsChanged();
    void familyChanged();
    // rows: { folderIndex, path, drive, label, freeBytes, totalBytes, isDefault }
    void steamLibrariesReady(QVariantList libraries, bool clientRoute);
    // Epic
    void ownedEpicGamesChanged();
    void epicAccountChanged();
    void epicInstallsChanged();
    void epicUpdatesChanged();
    void epicImportableChanged();
    // EpicLogin.qml should read a fresh authorizationCode from its session.
    void epicCodeWanted();
    // The clipboard watcher took a code and is signing in with it.
    void epicClipboardCodeTaken();
    // { drive, label, path, freeBytes, isDefault } rows.
    void epicDrivesReady(QVariantList drives);
    // An install could not be started at all; `message` is for the player.
    void steamInstallFailed(int appid, QString message);
    // A walk requestInstallSize() started has finished. bytes is -1 when the
    // folder could not be read at all.
    void installSizeReady(QString installDir, double bytes);

private:
    QVariantList            m_gameList;
    // Row positions in m_gameList by installDir and by exact name, for
    // gameDetailsFor*(). Every card in the library grid asks on creation, and
    // a linear scan copying each row's map made that O(library) per card --
    // twice over for a Played row with no install directory. Rebuilt lazily
    // on the next lookup after invalidateGameIndex(), which every write to
    // m_gameList calls.
    mutable QHash<QString, int> m_rowByInstallDir;
    mutable QHash<QString, int> m_rowByName;
    mutable bool                m_gameIndexValid = false;
    void invalidateGameIndex() { m_gameIndexValid = false; }
    void ensureGameIndex() const;
    QVariantList            m_recommendationList;
    QVariantList            m_wishlist;
    QVariantList            m_favoriteSnapshots;
    // Persisted play history. Keyed by the same playtime key stats_manager uses,
    // and only ever added to, so an uninstalled game keeps its row.
    QVariantList            m_playedLedger;
    // Games removed from the library. Records rather than bare names: identity
    // is appid / installDir / canonical name in that order, and only a record
    // can carry all three.
    QVariantList            m_removed;
    std::vector<BridgeGame> m_internalGames;
    bool                    m_isLoading   = false;
    bool                    m_rescanQueued = false;  // scan requested while one was running
    // Renames whose IGDB / artwork pass is still running. A scan waits for
    // them, or its Steam baseline import could race the playtime rekey.
    int                     m_renamesInFlight = 0;
    bool                    m_isRecommendationLoading = false;
    bool                    m_catalogRefreshing = false;
    // When maybeAutoFetchCatalog() last started a fetch. Invalid until the
    // first one, and invalidated again when credentials start working.
    QElapsedTimer           m_catalogAutoFetchClock;
    QString                 m_catalogPhase;
    int                     m_catalogFetched = 0;
    // How many unowned candidates the last run had to choose from. Zero means
    // the catalog was never fetched, which is what maybeAutoFetchCatalog() acts
    // on.
    int                     m_discoverCandidateCount = 0;
    // Days since the catalog was fetched, from the last run's sidecar; -1 when
    // unknown. maybeAutoFetchCatalog() refreshes once this reaches 5.
    double                  m_catalogAgeDays = -1.0;
    // Catalog rows that are not on PC, from the last run's sidecar; -1 when
    // unknown. 0 with a platform ticked means the catalog was fetched
    // PC-only, and maybeAutoFetchCatalog() downloads the rest.
    int                     m_catalogNonPcRows = -1;
    // Whether this install has ever stored the full pool: every platform plus
    // a complete Steam step. Saved in settings. Until it has,
    // maybeAutoFetchCatalog() downloads once more, up to
    // kFullCatalogMaxAttempts launches, so a Steam outage cannot turn into a
    // download on every start.
    bool                    m_fullCatalogFetched = false;
    int                     m_fullCatalogAttempts = 0;
    // Optimistic until a real call says otherwise, so a launcher that has not
    // contacted IGDB yet does not accuse the user of having bad keys.
    bool                    m_igdbAuthOk = true;
    bool                    m_artworkAuthOk = true;
    QString                 m_authBlocker;

    // Scan progress. Written from the scan thread through queued invocations,
    // so they are only ever touched on the main thread.
    bool                    m_scanActive = false;
    QString                 m_scanPhase;
    int                     m_scanDone  = 0;
    int                     m_scanTotal = 0;
    int                     m_artRevision = 0;
    // Coalesces artwork/metadata updates: without it a fast cache-hit scan
    // would emit a notify per game and re-run every bound expression in the
    // grid dozens of times a second.
    class QTimer           *m_artNotifyTimer = nullptr;
    // Appids handed to Steam's uninstall and not yet seen gone; see
    // watchSteamUninstall(). Stops a second press from starting a second poll.
    QSet<int>               m_pendingSteamUninstalls;
    void watchSteamUninstall(int appid);
    // Installs being followed, by appid. Polled once a second off the UI
    // thread while any is active; m_steamInstalls is what QML sees.
    struct InstallWatch {
        QString       name;
        QString       route;            // "client" or "dialog"
        QElapsedTimer clock;            // since the request
        bool          seenActive = false;   // Steam has picked it up
        bool          bytesLogged = false;
        int           lastDecile = -1;
        int           percent = 0;      // never goes down
        QString       phase;            // last logged phase
        // (ms since the request, bytes downloaded) over the last few seconds,
        // for the network rate: Steam reports only a disk-write rate.
        QList<QPair<qint64, qulonglong>> downloadSamples;
        // The player's last pause/resume, held against the poll for a few
        // seconds while Steam catches up; see pauseSteamInstall().
        bool          pendingPaused = false;
        QElapsedTimer pendingSince;     // invalid when nothing is pending
    };
    QHash<int, InstallWatch> m_installWatches;
    // Cancels still clearing files; installs of these wait. See cancelSteamInstall().
    QSet<int>               m_cancellingInstalls;
    QVariantMap             m_steamInstalls;
    QTimer                 *m_installPoll = nullptr;
    bool                    m_installPollBusy = false;
    void trackSteamInstall(int appid, const QString &route);
    void pollSteamInstalls();
    void applySteamInstallStatus(int appid, int phase, qulonglong done, qulonglong total,
                                 qulonglong downloaded, uint secondsLeft, const QString &source);
    void finishSteamInstall(int appid, const QString &outcome, bool rescan);
    void setSteamInstallPaused(int appid, bool paused);
    // Rewrites one entry's state in m_steamInstalls and notifies.
    void setSteamInstallState(int appid, const QString &state);
    QString ownedSteamName(int appid) const;
    // Riot installs handed to the Riot Client's uninstall; see
    // watchRiotUninstall(). Keyed by the lowercased install folder.
    QSet<QString>           m_pendingRiotUninstalls;
    // store names the app doing the removal, for the log line.
    void watchRiotUninstall(const fs::path &installDir,
                            const std::string &store = "Riot Client");

    // ---- Epic (vortex_bridge_epic.cpp) -------------------------------------
    // What a scan lists as Epic: the Epic Games Launcher's manifests plus
    // Legendary's installed.json, one row per app name (Legendary's wins).
    std::vector<EpicGame> collectEpicInstalls() const;
    static EpicGame epicGameOf(const BridgeGame &bg);
    // `legendary launch`; true once Legendary has started the game.
    bool legendaryLaunch(const EpicGame &game);
    void uninstallEpicGame(const BridgeGame &bg);
    void initEpic();                 // constructor: cache, pending installs
    // The end of every sign-in by code: flags, settings, the owned list.
    void finishEpicSignIn(bool ok, const QString &account, const QString &error);
    void loadOwnedEpicCache();
    void saveOwnedEpicCache() const;
    void rebuildOwnedEpicGames();
    void fetchOwnedEpicGames();      // `legendary list`, off the UI thread
    void checkEpicUpdates();         // `list-installed --check-updates`
    void refreshEpicImportable();
    // Epic's own lifetime playtime per game, imported once as each installed
    // game's starting playtime (as Steam's is) and shown on owned rows.
    void importEpicPlaytime();
    void startEpicJob(int kind, const QString &appName, const QString &title,
                      const QString &basePath, double percentBase);
    void onEpicJobProgress(const QString &appName);
    void onEpicJobFinished(const QString &appName, bool ok, bool stopped,
                           const QString &message);
    void setEpicInstallRow(const QString &appName, const QVariantMap &row);
    void saveEpicPending() const;
    void loadEpicPending();
    QString epicTitleFor(const QString &appName) const;
    QVariantMap ownedEpicEntry(const QString &appName) const;

    QVariantList m_ownedEpicAll;     // the whole owned list, as cached
    QVariantList m_ownedEpicGames;   // the part that is not installed
    bool         m_epicSignedIn = false;
    QString      m_epicAccount;
    QString      m_epicOwnedError;
    bool         m_epicOwnedInFlight = false;
    bool         m_epicCodeAsked = false;   // one re-auth per failure
    legendary::ClipboardCodeWatcher *m_epicClipboard = nullptr;   // created on first use
    QElapsedTimer m_epicOwnedClock;
    QVariantMap  m_epicInstalls;
    QVariantMap  m_epicUpdates;
    QVariantList m_epicImportable;
    QHash<QString, qint64> m_epicPlaytime;   // app name -> seconds, from Epic
    bool         m_epicPlaytimeInFlight = false;
    QElapsedTimer m_epicPlaytimeClock;
    bool         m_epicUpdateCheckInFlight = false;
    QElapsedTimer m_epicUpdateClock;
    // Legendary allows one process at a time on its installed.json; every
    // short call waits its turn on this.
    std::shared_ptr<std::mutex> m_legendaryMutex = std::make_shared<std::mutex>();
    struct EpicPending {
        int     kind = 0;            // legendary::Job::Kind
        QString title;
        QString basePath;
        double  percent = 0;         // overall, when it was last running
        double  percentBase = 0;     // overall % at the start of this run
        bool    paused = false;
        QStringList foldersBefore;   // basePath's folders before it started
        // Added to every run of this job: the shared-memory fix, once
        // Legendary has said the game needs it. Saved, so a resume uses it.
        QStringList extraArgs;
        int     lastLoggedDecile = -1;
        QList<QPair<qint64, double>> rateSamples; // (ms, MiB downloaded)
    };
    QHash<QString, EpicPending> m_epicPending;            // by app name
    QHash<QString, QPointer<legendary::Job>> m_epicJobs;  // running ones
    // Main thread only; the launch thread and the watch post their changes over.
    QStringList             m_launchingGames;
    QStringList             m_playRunning;    // started with PLAY
    QStringList             m_watchRunning;   // timed by m_watch, by name
    QSet<QString>           m_watchDirs;      // and by lowercase install folder
    void setLaunchState(const QString &name, bool launching, bool running);
    QHash<QString, QString> m_launchDirs;     // launched name -> install folder
    // switch_emulators.txt. Main thread only; a launch takes a copy of the
    // emulator it starts.
    SwitchSettings m_switch;
    bool m_switchScanning = false;
    void saveSwitchSettings();
    // Lowercase install folder -> the key a running PLAY records under, and the
    // keys a scan has replaced since. See followPlayKeys().
    QHash<QString, QString> m_playKeys;
    QHash<QString, QString> m_keyMoves;
    void followPlayKeys();
    QStringList currentNames(const QStringList &launched) const;
    // Names the folders in m_watchDirs from the library as it is now.
    void updateWatchRunning();

    // Times games started outside Vortex. Shared with the launch threads,
    // which outlive the bridge when Vortex closes mid-game.
    std::shared_ptr<LibraryWatch> m_watch;
    // m_internalGames carries final playtime keys: false from a scan's first
    // pass until it has resolved them.
    bool                    m_libraryResolved = false;
    // tray_watchlist.txt, which both watchers read, from the library as it is.
    void updateWatchlist();

    // Sessions that reached the stats file since the last refresh.
    class QTimer           *m_recordedTimer = nullptr;
    QSet<QString>           m_recordedKeys;
    bool                    m_recordedByPlay = false;
    QDateTime               m_recordedSince;       // when the first of them arrived
    void queueRecordedRefresh(const QStringList &keys, bool fromPlay);
    void applyRecordedSessions();
    // Rebuilds those rows in place (all of them for an empty set), which keeps
    // the grid's scroll position where refreshGameList() would lose it.
    void refreshPlayedRows(const QSet<QString> &keys);

    // What a play-data sync is for; combined when several wait on one.
    enum PlaySync {
        SyncIfMaterial = 0,   // re-rank only on MATERIAL=1
        SyncAlwaysRank = 1,
        SyncSession    = 2,   // a session was just recorded
        SyncFromPlay   = 4,   // and it came from a PLAY
    };
    bool                    m_syncRunning = false;
    int                     m_syncQueued = -1;     // PlaySync bits, -1 for none
    // The sessions a queued sync is to judge, merged like the bits.
    QSet<QString>           m_syncQueuedJudge;
    QDateTime               m_syncQueuedSince;
    // judgeKeys/judgeSince name the sessions just recorded, which the script
    // reports on (SESSION=) whether or not this run is the one inserting them.
    void syncPlayData(int flags, const QSet<QString> &judgeKeys = {},
                      const QDateTime &judgeSince = {});
    bool                    m_recommendationQueued = false;  // coalesced by the debounce timer
    // "Loading recommendations..." is shown for the first run after boot only;
    // later refreshes keep whatever the header already says.
    bool                    m_initialLoadStatusShown = false;
    // Neutral (see MOOD_LABELS in analytics/scoring.py). With no mood chosen
    // yet, apply none rather than silently using Chill's weights.
    int                     m_currentMood = 3;
    // Unlike mood, which is a per-session choice and resets to Neutral each
    // launch, this is a preference about how the app behaves and persists.
    bool                    m_curatedOnly = false;
    bool                    m_ignorePlayedGames = false;
    bool                    m_ignoreLikedGames = false;
    QStringList             m_enabledPlatforms;
    QVariantList            m_platformGroups;
    // Every id platformGroups offers, "__other__" included; setters validate
    // against it.
    QSet<QString>           m_platformIds;
    QVariantMap             m_platformCounts;
    bool                    m_reserveDiscoverSlots = true;
    int                     m_reservedDiscoverSlotCount = 3;
    bool                    m_useSteamPlaytime = false;
    bool                    m_runInTray = false;
    bool                    m_startWithWindows = false;
    QVariantList            m_unassignedSessions;
    // Polls for VortexTray.exe to finish a session it was still recording when
    // the launcher opened, then picks that session up. See watchForTrayExit().
    class QTimer           *m_trayWaitTimer = nullptr;
    void        watchForTrayExit();
    void        loadUnassignedSessions();
    // Writes the Run value (or removes it) to match m_runInTray && m_startWithWindows.
    void        applyStartWithWindows() const;
    // installed_games.txt, the analytics sync, then a re-rank, off the UI
    // thread, for playtime changed by hand.
    void        resyncPlayData();
    bool                    m_trailersStartMuted = false;
    int                     m_trailerQuality = 0;      // 0 = Auto
    double                  m_cardScale = 0.85;
    bool                    m_hideCardTitles = true;
    bool                    m_upcomingHypedOnly = true;

    // ---- Owned Steam games ------------------------------------------------
    bool                    m_showUninstalled = false;
    // One Steam store session per account: SteamID64 (string) ->
    // { profile: WebEngine storage name, state: "ok" | "expired" }. Persisted.
    QJsonObject             m_steamSessions;
    // The single profile ("VortexSteam") from before sessions were kept per
    // account. Its account is unknown until a read through it says; then
    // it joins m_steamSessions. "" once settled.
    QString                 m_steamLegacyProfile;
    bool                    m_steamLegacyAsked = false;
    // The account the Steam client is on (steam_current_steamid()), and the
    // value one poll ago, so a switch only counts once it has held.
    unsigned long long      m_steamActiveId = 0;
    unsigned long long      m_steamActiveCandidate = 0;
    class QTimer           *m_steamAccountTimer = nullptr;
    // A sign-in landed on a different account than the client's.
    bool                    m_steamWrongAccount = false;
    QElapsedTimer           m_steamAskClock;      // since the last ask
    QJsonObject activeSteamSession() const;
    void        pollSteamAccount();
    void        applySteamAccount(unsigned long long id);
    void        loadSteamCachesFor(unsigned long long id);
    // Everything the account owns, as GetOwnedGames last answered: appid,
    // name, playtimeMinutes, lastPlayed. Cached on disk so the list shows at
    // startup and offline; rebuildOwnedSteamGames() narrows it to what is not
    // installed.
    QVariantList            m_ownedSteamAll;
    QVariantList            m_ownedSteamGames;
    // What the account's Steam Family shares with it: appid, name, ownerIds
    // (SteamID64 strings), playtimeMinutes, lastPlayed. Same lifetime as
    // m_ownedSteamAll, cached beside it as steam_family_cache.json.
    QVariantList            m_familySteamAll;
    QVariantMap             m_familyMembers;
    // Per account (steam_family_cache_<id>.json); 0 is the file from before
    // caches were kept per account.
    fs::path    familySteamCachePath(unsigned long long id) const;
    void        saveFamilySteamCache(unsigned long long id, const QVariantList &apps,
                                     const QVariantMap &members) const;
    QString                 m_ownedFetchError;    // last fetch's failure, "" when fine
    QElapsedTimer           m_ownedFetchClock;    // since the last successful fetch
    void        requestOwnedSteamRefresh(bool force);
    void        rebuildOwnedSteamGames();
    void        loadOwnedSteamCache();
    void        saveOwnedSteamCache(unsigned long long id, const QVariantList &list) const;
    fs::path    ownedSteamCachePath(unsigned long long id) const;

    // Covers that replaced a missing library_600x900.jpg, by appid:
    // { cover, at, fromSgdb }. On disk as owned_steam_art.json so the chain
    // runs once per machine; a header.jpg stand-in asks SteamGridDB again
    // after a week.
    QHash<int, QVariantMap> m_ownedArtCache;
    QHash<int, QString>     m_ownedCoverOverride;   // this session's answers
    QSet<int>               m_ownedArtAsked;        // queued, in flight or answered
    QSet<QString>           m_ownedArtDeadChecked;  // cached grids HEAD-checked this session
    QList<int>              m_ownedArtQueue;
    int                     m_ownedArtRunning = 0;
    fs::path    ownedArtCachePath() const;
    void        loadOwnedArtCache();
    void        saveOwnedArtCache() const;
    bool        ownedArtCacheIsFresh(int appId) const;
    void        pumpOwnedArtLookups();
    void        setOwnedSteamCover(int appId, const QString &url, bool definitive,
                                   bool fromSgdb);
    QString                 m_recommendationStatus = "Recommendations not loaded";
    fs::path                m_baseDir;    // resolved project root (contains Images/)

    void        setLoading(bool val);

    // Scan progress plumbing. setScanProgress() and updateGameRow() touch
    // member state and so must run on the main thread; reportScanProgress()
    // and updateGameRow() are the thread-safe entry points the scan lambda
    // calls, and marshal internally.
    void        setScanProgress(bool active, const QString &phase, int done, int total);
    void        reportScanProgress(const QString &phase, int done, int total);
    void        updateGameRow(int index, const BridgeGame &game);
    void        scheduleArtNotify();
    void        setCatalogProgress(const QString &phase, int fetched);
    void        reportCatalogProgress(const QString &phase, int fetched);

    // Starts the one-time catalog download when this install has never had
    // one and IGDB credentials are available.
    void        maybeAutoFetchCatalog();
    // Reads analytics/platforms.json into m_platformGroups / m_platformIds.
    // Before loadSettings(), which validates the saved selection against it.
    void        loadPlatformGroups();
    // Persist, notify, re-rank -- and fetch at once when the first platform
    // was just ticked. Shared by both platform setters.
    void        applyEnabledPlatforms(QStringList ids);

    // Fire-and-forget diagnostics for a clicked recommendation.
    void        explainGameToLog(const QString &name,
                                    const QStringList &extraArgs = QStringList());

    // Everything known about one game, printed when its profile opens.
    void        logGameProfile(const QString &name);
    void        setRecommendationLoading(bool val);
    void        setRecommendationStatus(const QString &status);
    QVariantMap buildGameMap(const BridgeGame &bg) const;

    void        loadWishlist();
    void        saveWishlist() const;
    fs::path    wishlistPath() const;

    // ---- Removed games ----------------------------------------------------
    void        loadRemovedGames();
    void        saveRemovedGames() const;
    fs::path    removedGamesPath() const;

    // Name-only match, for the lists that hold snapshots rather than live rows
    // (favourite snapshots, the played ledger).
    bool        isRemovedName(const QString &name) const;

    // ---- Played ledger ----------------------------------------------------
    // Same reasoning as the wishlist and the favourite snapshots: an entry with
    // no row in gameList has nothing to draw a card or a details page from, so
    // each one carries a renderable copy of its metadata.
    void        loadPlayedLedger();
    void        savePlayedLedger() const;
    fs::path    playedLedgerPath() const;

    // Backfills the ledger from playtime_stats.txt, which has been accumulating
    // since long before this tab existed. Without it a first run shows only the
    // games that happen to be installed right now, which is the opposite of the
    // point.
    void        seedPlayedLedgerFromStats();
    void        backfillPlayedLedgerMetadata();

    // Upserts a snapshot for every live row with playtime on it. This is also
    // the only path that captures a Steam game played entirely outside Vortex:
    // its total comes from localconfig.vdf while it is installed, and the ledger
    // is what keeps it afterwards.
    void        syncPlayedLedger();

    // Removes the rows filed under a playtime key whose hours rekey_play_stats()
    // has moved elsewhere. Left behind, each would show up as a second,
    // uninstalled copy of the game; the next syncPlayedLedger() writes the row
    // under the new key.
    void        dropPlayedKey(const QString &key);

    // General app settings, so later toggles have somewhere to live rather
    // than each growing its own file.
    void        loadSettings();
    void        saveSettings() const;
    fs::path    settingsPath() const;

    // Renderable copies of favourited games that are not installed. Without
    // these a hearted Discover pick is stored in preferences.json but has no
    // row anywhere to draw a card from.
    void        loadFavoriteSnapshots();
    void        saveFavoriteSnapshots() const;
    void        updateFavoriteSnapshot(const QString &name, bool favorited);
    fs::path    favoriteSnapshotPath() const;

    // Appends one NDJSON line to analytics/feedback_events.log. The launcher
    // does not link libpq, so Python ingests the log into Postgres.
    void        appendFeedbackEvent(const QVariantMap &fields);

    // Live art for every unowned row -- recommendations, wishlist, favourites,
    // played. None of them keep image files on disk: prepareLiveArtwork()
    // points a row's art slots at remote URLs (from the cache when it has the
    // game) and queues resolveLiveArtwork() for the rest, which looks up
    // SteamGridDB's URLs, falling back to Steam's CDN probed with HEAD.
    // applyLiveArtwork() caches the answer and writes it into every row of
    // that name. `urgent` puts a game at the front of the queue -- a visible
    // Discover pick, or the one a details page just opened on.
    void        prepareLiveArtwork(QVariantMap &row, bool urgent = false);
    void        resolveLiveArtwork(const QString &name, bool urgent = false);
    void        pumpLiveArtwork();
    void        finishLiveArtwork(const QString &name, const QVariantMap &art,
                                  bool definitive);
    void        applyLiveArtwork(const QString &name, const QVariantMap &art,
                                 bool definitive);
    QVariantMap savedRowFor(const QString &name) const;
    // A Discover page starts its SteamGridDB lookup as it opens, before IGDB
    // has said which Steam app the game is. An answer that still wants Steam's
    // CDN parks here, by lower-cased name, until IGDB lands with the app id or
    // the page gives up waiting for it.
    bool        liveArtAwaitsBrowseAppId(const QString &name) const;
    void        releaseLiveArtAwaitingBrowse(const QString &answered = QString());
    QHash<QString, QVariantMap> m_liveArtAwaitingBrowse;

    // live_artwork.json: the URLs each lookup found, keyed by lower-cased
    // name, so a game is asked about once per machine rather than once per
    // run of the recommender.
    fs::path    liveArtCachePath() const;
    void        loadLiveArtCache();
    void        saveLiveArtCache() const;
    bool        liveArtCacheIsFresh(const QString &name) const;
    QHash<QString, QVariantMap> m_liveArtCache;

    // What SteamGridDB has said about a game's grid. `known` is false until it
    // has answered, and IGDB's cover is shown only when it is known and `url`
    // is empty -- never as a stand-in that SteamGridDB's grid then replaces.
    // Known from a definitive live_artwork.json entry, or from this session's
    // m_liveCoverAnswers: an answer that reached SteamGridDB but was not
    // cached (Steam's CDN went unasked or offline) still settles the grid.
    struct LiveCoverAnswer {
        bool    known = false;
        QString url;
    };
    LiveCoverAnswer liveCoverAnswer(const QString &name) const;
    void        noteLiveCoverAnswer(const QString &name, QString grid);
    // Whether the open Discover page is on `name`, under IGDB's title or the
    // Steam name its lookup went out under.
    bool        browseDetailsAreFor(const QString &name) const;
    // Copies liveCoverAnswer() onto a Discover page's details, for
    // BrowseDetails.qml's cover and its last-resort banner.
    void        setBrowseCover(QVariantMap &details, const QString &name) const;
    // Lower-cased name -> SteamGridDB's grid URL, empty for none, for every
    // answer this session that reached SteamGridDB.
    QHash<QString, QString> m_liveCoverAnswers;

    // Names (lower-cased) asked about this session, the ones still waiting,
    // and how many lookups are running. Capped: a played history can hold
    // dozens of unowned rows, and each lookup is four SteamGridDB requests.
    QSet<QString>           m_liveArtAsked;
    QStringList             m_liveArtQueue;
    int                     m_liveArtRunning = 0;
    // Queued or in flight right now -- unlike m_liveArtAsked, which also holds
    // lookups that ended without a definitive answer. A Discover page holds
    // IGDB's banner back only while its game is in here.
    QSet<QString>           m_liveArtPending;
    // Live art URLs liveArtFailed() has checked this session, so one image
    // erroring on every card that shows it costs a single HEAD.
    QSet<QString>           m_liveArtDeadChecked;
    // Strips one dead URL from every list's rows of `name`, refilling the
    // slots from the fallbacks, and saves and emits what changed.
    void        dropDeadLiveArt(const QString &name, const QString &url);

    // The metadata counterpart of applyLiveArtwork(): writes one resolved IGDB
    // id's fields into every list holding that name, and emits for each.
    void        applyResolvedMetadata(const QString &name, long long igdbId);

    // Names this session has asked IGDB about. Entered before the request and
    // cleared only when one comes back with an id, so it covers both "already
    // in flight" and "IGDB has no answer for this" -- the second of which would
    // otherwise repeat the lookup on every page open. Session-lived on purpose:
    // igdb_resolve_game() persists what it learns, so a restart costs at most
    // one more request per unresolvable title.
    QSet<QString>           m_metadataAsked;

    // requestInstallSize(): last answer per lower-cased install folder, and
    // the folders whose walk is still running, so reopening the page while a
    // big install is being counted does not start a second walk.
    QHash<QString, qint64>  m_installSizes;
    QSet<QString>           m_installSizesPending;

    class QNetworkAccessManager *m_network = nullptr;
    // Coalesces bursts of refresh requests. A member, not a function-local
    // static: the static was parented to `this` and would dangle if a second
    // bridge were ever constructed.
    class QTimer *m_debounce = nullptr;

    // ---- Browse ------------------------------------------------------------
    QVariantList            m_browseResults;
    bool                    m_browseSearching = false;
    QString                 m_browseStatus;
    QVariantMap             m_browseDetails;
    bool                    m_browseDetailsLoading = false;
    QVariantMap             m_browseReviews;
    bool                    m_browseReviewsLoading = false;
    QVariantList            m_browseTrailers;
    bool                    m_browseTrailersLoading = false;
    QVariantList            m_browseNewReleases;
    bool                    m_browseNewReleasesLoading = false;
    QString                 m_browseNewReleasesStatus;
    // Started on each successful fetch; invalid until the first one.
    QElapsedTimer           m_browseNewReleasesClock;
    QVariantList            m_browseUpcoming;
    bool                    m_browseUpcomingLoading = false;
    QString                 m_browseUpcomingStatus;
    QElapsedTimer           m_browseUpcomingClock;
    // Bumped per fetch, so a reply from before the hype filter flipped is dropped.
    int                     m_browseUpcomingSeq = 0;
    // Bumped per request; a reply carrying an older number is stale.
    int                     m_browseSearchSeq  = 0;
    int                     m_browseDetailsSeq = 0;
    // Discover-shaped rows for every details page opened this session, so the
    // wishlist, favourite and played paths have something to snapshot from.
    QVariantList            m_browseSnapshots;
    // Raw IGDB facts keyed by canonical name, for save_game_metadata() when a
    // browse game is marked played: the recommender needs its genres.
    QHash<QString, QVariantMap> m_browseMetadata;
    // IGDB's raw /games and /game_time_to_beats answers by IGDB id, so a
    // details page opened again this session skips both requests.
    QHash<qlonglong, QPair<QByteArray, QByteArray>> m_browseDetailsCache;
    // Steam's review summary and top reviews by app id, as the page shows
    // them; only successful answers, for this session.
    QHash<int, QVariantMap> m_browseReviewsCache;
    // Steam's trailers by app id, and the app id Steam's store search found
    // for a canonical name (0 for none). Trailers are kept as Steam gives
    // them -- {name, thumb, mp4, hls} -- since the loopback URL an HLS stream
    // plays through is only good for this run; see trailersForPage().
    QHash<int, QVariantList> m_browseTrailersCache;
    // Serves Steam's HLS trailers as one-variant playlists; see
    // trailer_playlist_server.h for why. Created with the first trailer list.
    class TrailerPlaylistServer *m_trailerServer = nullptr;
    QHash<QString, int>     m_steamSearchCache;

    // ── Details cache on disk ──────────────────────────────────────────────
    // The four caches above are saved to details_cache.json, so a details
    // page opens on what it showed last time instead of waiting. These hold
    // when each entry was fetched (seconds since the epoch); a page uses an
    // entry of any age, and prefetchLibraryDetails() refreshes the stale ones.
    QHash<qlonglong, qint64> m_browseDetailsAt;
    QHash<int, qint64>       m_browseReviewsAt;
    QHash<int, qint64>       m_browseTrailersAt;
    QHash<QString, qint64>   m_steamSearchAt;
    class QTimer            *m_detailsSaveTimer = nullptr;
    // The library prefetch: one batched IGDB query in flight at a time, then
    // Steam's reviews and trailers paced out one request per tick.
    bool                     m_detailsPrefetching = false;
    struct SteamPrefetchJob { bool trailers; int appId; };
    QList<SteamPrefetchJob>  m_steamPrefetchQueue;
    class QTimer            *m_steamPrefetchTimer = nullptr;

    fs::path     detailsCachePath() const;
    void         loadDetailsCache();
    void         saveDetailsCache() const;
    void         scheduleDetailsCacheSave();
    void         prefetchLibraryDetails();
    void         queueSteamPrefetch(const QList<int> &appIds);
    void         pumpSteamPrefetch();
    QVariantList trailersForPage(const QVariantList &raw);

    void        applyBrowseResults(int seq, const QByteArray &json, const QString &error);
    void        applyNewReleases(const QByteArray &json, const QString &error);
    void        applyUpcoming(int seq, const QByteArray &json, const QString &error);
    void        applyBrowseDetails(int seq, const QByteArray &game, const QByteArray &ttb,
                                   const QString &error);
    void        fetchSteamReviews(int seq, int appId);
    void        loadBrowseTrailers(int seq);
    void        adoptSearchedSteamAppId(int seq, int appId);
    void        fetchSteamTrailers(int seq, int appId);
    void        setBrowseTrailers(const QVariantList &trailers, bool loading = false);
    void        queryBrowseDetails(int seq, qlonglong igdbId);
    void        finishUnresolvedBrowseDetails(int seq);

    // The best renderable row for an unowned game, from whichever list holds
    // one. Shared by the wishlist, favourite and played snapshot paths.
    QVariantMap snapshotFromLists(const QString &name) const;

    // NAME|IGDB_ID|ADDED_AT for every manual played row, for sync_local_data.py.
    void        writeManualPlayed() const;

    // Runs recommend.py immediately. Public callers go through
    // loadRecommendations(), which debounces -- every heart click used to spawn
    // its own Python interpreter.
    void        startRecommendationRun();
};

#endif // VORTEX_BRIDGE_H
