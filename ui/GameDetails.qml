pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Effects
import Vortex

Popup {
    id: detailsRoot

    property string selectedGameName: ""
    // Which surface opened this page, so a launch can be attributed to it.
    property string launchOrigin: "Library"
    property var api: vortexApi

    // Whichever input moved last owns the highlights — a cursor left sitting on
    // a button would otherwise stay lit next to the one the pad is moving.
    property var pad: controller
    readonly property bool padInControl: detailsRoot.pad ? detailsRoot.pad.padInControl : false
    readonly property bool mouseInControl: !detailsRoot.padInControl
    property var gameData: findGameData()

    // ── IGDB details, Steam reviews and trailers ────────────────────────────
    // The same answer BrowseDetails reads, fetched for this game by name. The
    // bridge holds one such answer at a time; only one details page is ever
    // open, and loadDetails() runs on every open, so it is always this game's.
    readonly property var details: detailsRoot.api && detailsRoot.api.browseDetails
                                   ? detailsRoot.api.browseDetails : ({})
    readonly property var reviews: detailsRoot.api && detailsRoot.api.browseReviews
                                   ? detailsRoot.api.browseReviews : ({})
    readonly property bool loading: !!detailsRoot.api && detailsRoot.api.browseDetailsLoading

    // The IGDB and Steam sections sit folded away under SHOW MORE: a library
    // page is mostly opened to play, so it leads with that and the path.
    // Folded again whenever the page closes or moves to another game.
    property bool metadataExpanded: false

    function loadDetails() {
        if (detailsRoot.api && detailsRoot.gameData && detailsRoot.gameData.name)
            detailsRoot.api.loadBrowseDetailsForGame(detailsRoot.gameData.name)
    }

    // The sections IGDB fills fade and drift up into place once it answers,
    // one after another, as on BrowseDetails.
    property real reveal: 1.0
    onLoadingChanged: {
        revealAnim.stop()
        if (detailsRoot.loading) detailsRoot.reveal = 0.0
        else revealAnim.start()
    }
    NumberAnimation {
        id: revealAnim
        target: detailsRoot; property: "reveal"
        from: 0.0; to: 1.0; duration: 750
    }
    function revealAt(index) {
        const t = Math.max(0, Math.min(1, (detailsRoot.reveal - index * 0.12) / 0.55))
        return 1 - Math.pow(1 - t, 3)
    }

    // Screenshots, trailers and which of them is open full size; shared with
    // BrowseDetails.qml. Holds the lightboxes' arrow and Space shortcuts.
    DetailsMedia {
        id: pageMedia
        api: detailsRoot.api
        details: detailsRoot.details
        active: detailsRoot.visible
    }

    // The pad's walk down the page: the action row, then each section below
    // it. See DetailsPadFocus.qml.
    DetailsPadFocus {
        id: pageFocus
        view: body
        wheel: bodyWheel
        media: pageMedia
        about: aboutSection
        facts: factsSection
        trailers: trailerStrip
        screenshots: screenshotStrip
        reviews: reviewsSection
        sectionsShown: detailsRoot.metadataExpanded
        onExpandRequested: detailsRoot.metadataExpanded = true
    }
    // The action row only shows its selection while the pad is on it.
    readonly property bool actionsFocused: pageFocus.zone === "actions"

    // What main.qml's controller hint bar reads to say what A does here.
    readonly property string padZone: pageFocus.zone
    readonly property bool trailerOpen: pageMedia.trailerIndex >= 0
    readonly property bool lightboxOpen: pageMedia.lightboxIndex >= 0
    readonly property bool trailerFullscreen: pageMedia.trailerFullscreen
    readonly property bool hasStoryline: !!detailsRoot.details && !!detailsRoot.details.storyline
    readonly property bool hasFolder: localActions.visible || openFolderButton.visible

    // LB + Y: the folder button beside the game's path, when it has one.
    function openFolder() {
        if (!detailsRoot.api || !(localActions.visible || openFolderButton.visible))
            return false
        detailsRoot.api.openInstallFolder(pathBox.installDir)
        return true
    }

    // Right stick: scroll the page, wherever the selection is.
    function scrollStep(direction) {
        if (pageMedia.anyOpen || detailsRoot.editingAny)
            return
        pageFocus.scrollStep(direction)
    }

    // Esc closes an open lightbox rather than the page; closePolicy leaves
    // Escape alone while one is up.
    Shortcut {
        sequence: "Esc"
        enabled: detailsRoot.visible && pageMedia.anyOpen
        onActivated: pageMedia.handleBack()
    }

    // ── Controller focus ─────────────────────────────────────────────────────
    // -1 means "mouse only", so nothing is outlined until the pad opens this
    // page. Uninstall is the last stop on the same left/right run as everything
    // else — parking it off-axis only made it look like the selection vanished.
    // Owned games get Play / Favourite / Uninstall; unowned discovery picks get
    // Check on Steam / Favourite / Wishlist, the first slot skipped for a game
    // that is not on Steam (see hasPlaySlot).
    readonly property bool isOwned:
        !!detailsRoot.gameData && detailsRoot.gameData.matched !== false

    readonly property int actionPlay: 0        // doubles as "Check on Steam" when unowned
    readonly property int actionFavorite: 1
    readonly property int actionUninstall: 2   // doubles as "Add to Wishlist" when unowned
    readonly property int actionCount: 3
    property int focusedAction: -1

    // isWishlisted() is a plain method, not a bindable property, so bumping
    // this is what re-evaluates the button's saved state.
    property int wishlistRevision: 0

    // The exe just picked through "Change executable". The bridge patches the
    // row in place, which does not re-run findGameData(), so the menu reads
    // this until the page moves to another game.
    property string exeOverride: ""

    // Title rename. editingTitle swaps the heading for an input; renaming
    // marks the selectedGameName change a commit makes, so it is not handled as
    // the user opening a different game.
    property bool editingTitle: false
    property bool renaming: false
    readonly property bool canRename:
        detailsRoot.isOwned && !!detailsRoot.api && !detailsRoot.api.isLoading
        // Only a PLAY locks the edits: a game started outside may be up all
        // day, and the bridge saves its time before it changes anything.
        && !detailsRoot.gameLaunching
        && detailsRoot.api.playRunningGames.indexOf(detailsRoot.playName) < 0
        && !!detailsRoot.gameData && !!detailsRoot.gameData.installDir

    // Playtime edit: hours, Tab, minutes. Not for a Steam game showing Steam's
    // own figure (idleDeducted false), which nothing here can change.
    property bool editingPlaytime: false
    readonly property bool editingAny: detailsRoot.editingTitle || detailsRoot.editingPlaytime
    readonly property bool canEditPlaytime:
        detailsRoot.canRename && !!detailsRoot.gameData.idleDeducted
    // Set when an edit clamped up to the time Vortex recorded; cleared by a timer.
    property string playtimeNote: ""

    // Windows' own icon font. Win11 ships Segoe Fluent Icons, Win10 only MDL2;
    // the codepoints are shared.
    readonly property string iconFont:
        Qt.fontFamilies().indexOf("Segoe Fluent Icons") >= 0
            ? "Segoe Fluent Icons" : "Segoe MDL2 Assets"

    readonly property int steamAppId:
        detailsRoot.gameData && detailsRoot.gameData.steamAppId
            ? detailsRoot.gameData.steamAppId : 0

    // ── Banner sources ───────────────────────────────────────────────────────
    // Whether heroPath is genuinely wide art is decided from the loaded image,
    // not from where it came from. Three things reach this slot and only the
    // first is a banner: Steam's library_hero.jpg at 1920x620, IGDB's t_720p
    // at 540x720, and the cover the bridge aliases in when neither exists, at
    // 264x352. The last two are portrait, and cropping a portrait into a
    // 1720x490 banner is the upscale that made this page look broken — so the
    // shape of what actually loaded is what picks the treatment.
    readonly property string heroSource:
        detailsRoot.gameData ? (detailsRoot.gameData.heroPath || "") : ""
    readonly property string logoSource:
        detailsRoot.gameData ? (detailsRoot.gameData.logoPath || "") : ""
    readonly property string coverSource:
        detailsRoot.gameData ? (detailsRoot.gameData.coverPath || "") : ""

    // A game with no Steam app id is taken as not on Steam, so an unowned one
    // gets no Check on Steam button and the pad skips its slot.
    readonly property bool hasPlaySlot: detailsRoot.isOwned || detailsRoot.steamAppId > 0
    readonly property int firstAction:
        detailsRoot.hasPlaySlot ? detailsRoot.actionPlay : detailsRoot.actionFavorite
    readonly property string steamUrl:
        "https://store.steampowered.com/app/" + detailsRoot.steamAppId + "/"

    // ── Uninstall confirm step ───────────────────────────────────────────────
    // Steam games hand off to Steam, which prompts on its own. A local game is
    // deleted off the disk by us, with nothing to undo it, so that one gets a
    // confirm row first. armedChoice follows the same -1 = "mouse only" rule as
    // focusedAction, and starts on CANCEL so a stray pad press deletes nothing.
    readonly property int armedDelete: 0
    readonly property int armedCancel: 1
    property bool uninstallArmed: false
    property int armedChoice: -1
    readonly property bool isLocalGame:
        !!detailsRoot.gameData && detailsRoot.gameData.source === "Local"
    // An Epic game. The Epic Games Launcher removes its own installs after its
    // own prompt; one Vortex installed through Legendary is deleted by us, so
    // that one gets the confirm row like a local game.
    readonly property bool isEpicGame:
        !!detailsRoot.gameData && detailsRoot.gameData.source === "Epic"
    readonly property string epicAppName:
        detailsRoot.isEpicGame ? (detailsRoot.gameData.epicAppName || "") : ""
    // A Switch ROM. Nothing to uninstall: the file is the user's, and Remove
    // from library hides it.
    readonly property bool isSwitchGame:
        !!detailsRoot.gameData && detailsRoot.gameData.source === "Switch"
    readonly property bool deletesFiles:
        detailsRoot.isLocalGame
        || (detailsRoot.isEpicGame && detailsRoot.gameData.epicViaLegendary === true)
    // The version an installed Epic game can update to, "" when none.
    readonly property string epicUpdate:
        (detailsRoot.api && detailsRoot.epicAppName !== "" && detailsRoot.isOwned)
            ? (detailsRoot.api.epicUpdates[detailsRoot.epicAppName] || "") : ""
    readonly property bool epicUpdating:
        !!detailsRoot.api && detailsRoot.epicAppName !== ""
        && !!detailsRoot.api.epicInstalls[detailsRoot.epicAppName]

    readonly property string playName: detailsRoot.gameData ? detailsRoot.gameData.name : ""
    // Where this game's launch is, from the bridge; drives the Play button.
    readonly property bool gameLaunching:
        !!detailsRoot.api && detailsRoot.playName !== "" && detailsRoot.api.launchingGames.indexOf(detailsRoot.playName) >= 0
    readonly property bool gameRunning:
        !!detailsRoot.api && detailsRoot.playName !== "" && detailsRoot.api.runningGames.indexOf(detailsRoot.playName) >= 0

    // Play does nothing while a launch is under way, and quits once it is up.
    function playOrQuit() {
        if (detailsRoot.playName === "" || !detailsRoot.api) return
        if (detailsRoot.gameRunning)
            detailsRoot.api.quitGame(detailsRoot.playName)
        else if (!detailsRoot.gameLaunching)
            detailsRoot.api.launchGameFrom(detailsRoot.playName, detailsRoot.launchOrigin)
    }

    // Click and pad both come through here, so adding plays the heart-box
    // drop either way -- and only then, never when a page opens on a game
    // that is already saved. Removing just shows the box open again.
    function toggleWishlist() {
        if (!detailsRoot.gameData || !detailsRoot.api) return
        const adding = !detailsRoot.isWishlisted
        detailsRoot.api.toggleWishlist(detailsRoot.gameData.name)
        detailsRoot.wishlistRevision++
        if (adding)
            wishlistButton.playHeartBox()
    }

    function requestUninstall() {
        if (!detailsRoot.gameData || !detailsRoot.api || detailsRoot.isSwitchGame)
            return
        if (!detailsRoot.deletesFiles) {
            if (detailsRoot.isEpicGame)
                detailsRoot.api.logEpic("EpicUninstall", "UNINSTALL pressed for "
                                        + detailsRoot.gameData.name + " (Epic launcher install)")
            detailsRoot.api.uninstallGame(detailsRoot.gameData.name)
            detailsRoot.close()
            return
        }
        detailsRoot.armedChoice =
            detailsRoot.focusedAction >= 0 ? detailsRoot.armedCancel : -1
        detailsRoot.uninstallArmed = true
    }

    function confirmUninstall() {
        if (!detailsRoot.gameData || !detailsRoot.api)
            return
        detailsRoot.cancelUninstall()
        if (detailsRoot.isEpicGame)
            detailsRoot.api.logEpic("EpicUninstall", "DELETE confirmed for "
                                    + detailsRoot.gameData.name)
        detailsRoot.api.uninstallGame(detailsRoot.gameData.name)
        detailsRoot.close()
    }

    function cancelUninstall() {
        detailsRoot.uninstallArmed = false
        detailsRoot.armedChoice = -1
    }

    function beginRename() {
        if (!detailsRoot.canRename || detailsRoot.editingAny) return
        detailsRoot.cancelUninstall()
        titleEdit.text = detailsRoot.gameData.name
        detailsRoot.editingTitle = true
        titleEdit.forceActiveFocus()
        titleEdit.selectAll()
    }

    function cancelRename() {
        detailsRoot.editingTitle = false
    }

    // Moves the page onto a renamed row without treating it as a new game.
    function followRename(installDir) {
        const live = detailsRoot.api.gameDetailsForInstallDir(installDir)
        if (!live || !live.name) return
        if (live.name !== detailsRoot.selectedGameName) {
            detailsRoot.renaming = true
            detailsRoot.selectedGameName = live.name
            detailsRoot.renaming = false
        }
        detailsRoot.gameData = live
    }

    // Empty puts the scanned title back; the bridge decides what that is, so
    // the page reads the name back rather than assuming the input's.
    function commitRename() {
        if (!detailsRoot.editingTitle) return
        detailsRoot.editingTitle = false
        if (!detailsRoot.gameData || !detailsRoot.api) return
        const typed = titleEdit.text.trim()
        if (typed === detailsRoot.gameData.name) return
        const installDir = detailsRoot.gameData.installDir
        if (detailsRoot.api.renameGame(installDir, typed)) {
            detailsRoot.followRename(installDir)
            // IGDB is searched by the new name from now on.
            detailsRoot.loadDetails()
        }
    }

    function beginPlaytimeEdit() {
        if (!detailsRoot.canEditPlaytime || detailsRoot.editingAny) return
        detailsRoot.cancelUninstall()
        const mins = Math.floor((detailsRoot.gameData.playtimeSeconds || 0) / 60)
        hoursEdit.text = Math.floor(mins / 60)
        minutesEdit.text = mins % 60
        detailsRoot.playtimeNote = ""
        detailsRoot.editingPlaytime = true
        hoursEdit.forceActiveFocus()
        hoursEdit.selectAll()
    }

    function cancelPlaytime() {
        detailsRoot.editingPlaytime = false
    }

    // Focus moving from hours to minutes is not the edit ending, so a lost
    // focus only commits once neither field has it.
    function playtimeFocusLost() {
        Qt.callLater(function() {
            if (detailsRoot.editingPlaytime && !hoursEdit.activeFocus && !minutesEdit.activeFocus)
                detailsRoot.commitPlaytime()
        })
    }

    function commitPlaytime() {
        if (!detailsRoot.editingPlaytime) return
        detailsRoot.editingPlaytime = false
        if (!detailsRoot.gameData || !detailsRoot.api) return
        const hours = parseInt(hoursEdit.text, 10) || 0
        const minutes = Math.min(59, parseInt(minutesEdit.text, 10) || 0)
        const asked = (hours * 60 + minutes) * 60
        if (Math.floor(asked / 60) === Math.floor((detailsRoot.gameData.playtimeSeconds || 0) / 60))
            return
        const installDir = detailsRoot.gameData.installDir
        if (!detailsRoot.api.setPlaytime(installDir, hours, minutes)) return
        const live = detailsRoot.api.gameDetailsForInstallDir(installDir)
        if (!live || !live.name) return
        detailsRoot.gameData = live
        // Never below what Vortex recorded: say so rather than silently
        // showing a different number than the one typed.
        if (Math.floor(live.playtimeSeconds / 60) > Math.floor(asked / 60)) {
            detailsRoot.playtimeNote = "Can't go below the " + live.playtime + " Vortex recorded"
            playtimeNoteTimer.restart()
        }
    }

    Timer {
        id: playtimeNoteTimer
        interval: 4000
        onTriggered: detailsRoot.playtimeNote = ""
    }

    // Back while armed drops the confirm row instead of the whole page; the
    // caller keeps the page open when this returns true.
    function handleBack() {
        if (detailsRoot.editingTitle) {
            detailsRoot.cancelRename()
            return true
        }
        if (detailsRoot.editingPlaytime) {
            detailsRoot.cancelPlaytime()
            return true
        }
        if (detailsRoot.uninstallArmed) {
            detailsRoot.cancelUninstall()
            return true
        }
        // Then an open screenshot or trailer.
        return pageMedia.handleBack()
    }

    function navigate(direction) {
        if (detailsRoot.editingAny)
            return
        if (detailsRoot.uninstallArmed) {
            // Armed, the pad only picks between DELETE and CANCEL.
            if (direction !== "left" && direction !== "right")
                return
            if (detailsRoot.armedChoice < 0) {
                detailsRoot.armedChoice = detailsRoot.armedCancel
                return
            }
            detailsRoot.armedChoice =
                detailsRoot.armedChoice === detailsRoot.armedDelete
                    ? detailsRoot.armedCancel
                    : detailsRoot.armedDelete
            return
        }
        // A lightbox open: left/right step through it, nothing else moves.
        if (pageMedia.navigate(direction))
            return
        // The sections below the action row: About, Details, the trailer and
        // screenshot rows and the reviews.
        if (pageFocus.navigate(direction))
            return
        // Every action sits in one row now, so up/down scroll the page the way
        // the Discover page does; left/right walk the row.
        if (direction === "up" || direction === "down") {
            // Down with nothing left to scroll unfolds SHOW MORE, so the pad
            // reaches the folded sections without a stop of its own.
            if (direction === "down" && !detailsRoot.metadataExpanded
                && body.contentY >= body.contentHeight - body.height - 1) {
                detailsRoot.metadataExpanded = true
                return
            }
            detailsRoot.scrollBy(direction === "down" ? 240 : -240)
            return
        }
        if (detailsRoot.focusedAction < 0) {
            detailsRoot.focusedAction = detailsRoot.firstAction
            return
        }
        const step = direction === "right" ? 1 : -1
        let next = (detailsRoot.focusedAction + step + detailsRoot.actionCount) % detailsRoot.actionCount
        if (next === detailsRoot.actionPlay && !detailsRoot.hasPlaySlot)
            next = (next + step + detailsRoot.actionCount) % detailsRoot.actionCount
        detailsRoot.focusedAction = next
    }

    function activateFocusedAction() {
        if (!detailsRoot.gameData || !detailsRoot.api || detailsRoot.editingAny)
            return
        if (detailsRoot.uninstallArmed) {
            if (detailsRoot.armedChoice === detailsRoot.armedDelete)
                detailsRoot.confirmUninstall()
            else if (detailsRoot.armedChoice === detailsRoot.armedCancel)
                detailsRoot.cancelUninstall()
            else
                detailsRoot.armedChoice = detailsRoot.armedCancel
            return
        }
        if (pageMedia.activate())
            return
        if (pageFocus.accept())
            return
        switch (detailsRoot.focusedAction) {
        case detailsRoot.actionPlay:
            if (detailsRoot.isOwned)
                detailsRoot.playOrQuit()
            else if (detailsRoot.hasPlaySlot)
                Qt.openUrlExternally(detailsRoot.steamUrl)
            else
                detailsRoot.focusedAction = detailsRoot.firstAction
            break
        case detailsRoot.actionFavorite:
            detailsRoot.api.updatePreference(detailsRoot.gameData.name, 1.0)
            break
        case detailsRoot.actionUninstall:
            if (detailsRoot.isOwned)
                detailsRoot.requestUninstall()
            else
                detailsRoot.toggleWishlist()
            break
        default:
            detailsRoot.focusedAction = detailsRoot.firstAction
        }
    }

    function findIn(list) {
        if (!list) return null;
        for (let i = 0; i < list.length; i++) {
            if (list[i].name === detailsRoot.selectedGameName) return list[i];
        }
        return null;
    }

    function findGameData() {
        if (!detailsRoot.api || detailsRoot.selectedGameName === "") return null;

        // The library first — an owned game always wins, so a title that is
        // both installed and present in the catalog opens as the owned copy.
        const owned = detailsRoot.findIn(detailsRoot.api.gameList);
        if (owned) return owned;

        // Then discovery picks and saved wishlist entries. Without these an
        // unowned game resolved to null and the whole page rendered blank,
        // since it has no row in the launcher's game list to read.
        // playedGames last: a game that is both played and installed was
        // already found above, so this only ever resolves the uninstalled ones.
        return detailsRoot.findIn(detailsRoot.api.recommendationList)
            || detailsRoot.findIn(detailsRoot.api.wishlistGames)
            || detailsRoot.findIn(detailsRoot.api.favoriteGames)
            || detailsRoot.findIn(detailsRoot.api.playedGames);
    }

    // A refresh must never blank the page under the user.
    //
    // findGameData() can only resolve an unowned favourite through
    // favoriteGames(), and taking the heart off drops it out of that list --
    // leaving the page they are still looking at with no row at all: no title,
    // no art, "Unknown" in every field. Nothing was deleted, so keep showing
    // what is on screen; opening another game or reopening this one goes
    // through onSelectedGameNameChanged, which assigns unconditionally and is
    // where a genuinely unresolvable name still has to end up null.
    function refreshGameData() {
        const found = detailsRoot.findGameData();
        if (found) {
            detailsRoot.gameData = found;
            return;
        }
        if (!detailsRoot.gameData)
            return;

        // The one field the kept row must not carry over. `status` is baked in
        // when the row is built and never rewritten, so holding 1.0 here would
        // keep the heart lit after the click that just cleared it. Zeroed, the
        // button falls through to favoriteGames(), which is live. A copy, not
        // an edit in place: assigning the same object back notifies nothing.
        if (detailsRoot.gameData.status === undefined
            || detailsRoot.gameData.status === 0.0)
            return;
        const kept = Object.assign({}, detailsRoot.gameData);
        kept.status = 0.0;
        detailsRoot.gameData = kept;
    }

    Connections {
        target: detailsRoot.api
        function onGameListChanged() { detailsRoot.refreshGameData(); }
        // Hearting no longer emits gameListChanged -- it patches the row in
        // place so the library grid keeps its scroll position -- so re-read the
        // row here too, or an un-hearted owned game keeps its stale status: 1.0
        // and the heart stays lit until the page is reopened.
        function onFavoritesChanged() { detailsRoot.refreshGameData(); }
        function onRecommendationListChanged() { detailsRoot.refreshGameData(); }
        function onWishlistChanged() {
            detailsRoot.refreshGameData();
            detailsRoot.wishlistRevision++;
        }
        function onPlayedGamesChanged() { detailsRoot.refreshGameData(); }
        // A rename rewrites the row in place, then again once its new art and
        // metadata land; neither notifies gameList.
        function onGameRowChanged(installDir) {
            if (detailsRoot.gameData && detailsRoot.gameData.installDir === installDir)
                detailsRoot.followRename(installDir);
        }
    }

    // A Discover pick resolves to its recommendationList entry, and that
    // entry's `status` is baked in at rank time and never rewritten -- so on an
    // unowned game the snapshot alone reads 0.0 forever and the heart never
    // lit. favoriteGames() is the live answer (it re-checks preferences.json)
    // and its favoritesChanged notify is exactly what updatePreference() emits.
    readonly property bool isFavorite: {
        if (!detailsRoot.gameData) return false
        if (detailsRoot.gameData.status === 1.0) return true
        return !!detailsRoot.api && !!detailsRoot.findIn(detailsRoot.api.favoriteGames)
    }

    readonly property bool isWishlisted:
        !!detailsRoot.api && !!detailsRoot.gameData
        && detailsRoot.wishlistRevision >= 0
        && detailsRoot.api.isWishlisted(detailsRoot.gameData.name)

    function scrollBy(delta) {
        bodyWheel.stop()
        const limit = Math.max(0, body.contentHeight - body.height)
        body.contentY = Math.max(0, Math.min(limit, body.contentY + delta))
    }

    // True once the page's own title has scrolled up under the sticky header,
    // which then carries it -- the same hand-off BrowseDetails does.
    property bool titleDocked: false

    function updateTitleDock() {
        const bottom = titleText.mapToItem(page, 0, titleText.height).y
        detailsRoot.titleDocked = bottom - body.contentY < stickyHeader.height
    }

    // Never carry an armed confirm across games or across an open/close cycle.
    // Before the entrance, so a hover while the page slides in still counts
    // as the visit's one sweep.
    onAboutToShow: {
        aboutSection.rearmSheen()
        factsSection.rearmSheen()
    }

    onOpened: {
        detailsRoot.cancelUninstall()
        detailsRoot.cancelRename()
        pageMedia.closeAll()
        pageFocus.reset()
        aboutSection.storyExpanded = false
        body.contentY = 0
        // Same game reopened: installDir has not changed, so count it again
        // here -- it may have updated or been patched since.
        yourGame.askSize()
        // Every open, not only a new game: another page may have loaded its
        // own game into the bridge's one details slot since.
        detailsRoot.loadDetails()
    }

    // Folded here rather than on open, so the page never animates shut
    // under its own entrance.
    onClosed: {
        pageMedia.closeAll()
        detailsRoot.metadataExpanded = false
    }

    onSelectedGameNameChanged: {
        if (detailsRoot.renaming)
            return;   // same game, new title -- followRename() sets gameData
        detailsRoot.cancelUninstall();
        detailsRoot.cancelRename();
        detailsRoot.exeOverride = "";
        detailsRoot.gameData = findGameData();
        if (detailsRoot.gameData && detailsRoot.api) {
            detailsRoot.api.logGameClick(detailsRoot.gameData.name, detailsRoot.gameData.genres, detailsRoot.gameData.tags);
            // Unowned picks have no SteamGridDB art. Ask for a hero and logo
            // here rather than when the list loads: this is the only place they
            // are ever shown, and the bridge no-ops on anything already cached
            // or already known to have none. The Connections block above swaps
            // them in when they land, so the page updates without reopening.
            if (!detailsRoot.isOwned) {
                detailsRoot.api.ensureArtwork(detailsRoot.gameData.name);
                // Same lazy deal for the text: a saved favourite whose list
                // entry is long gone has only a name, and this is where the
                // developer, genres and rating come back.
                detailsRoot.api.ensureMetadata(detailsRoot.gameData.name);
            }
        }
        // Moved to another game while showing; a closed page loads on open.
        if (detailsRoot.visible) {
            pageMedia.closeAll();
            pageFocus.reset();
            aboutSection.storyExpanded = false;
            detailsRoot.metadataExpanded = false;
            detailsRoot.loadDetails();
        }
    }

    // A trailer gone full screen takes the whole window; see DetailsMedia.qml.
    width: pageMedia.trailerFullscreen ? parent.width : parent.width * 0.9
    height: pageMedia.trailerFullscreen ? parent.height : parent.height * 0.9
    x: (parent.width - width) / 2; y: (parent.height - height) / 2
    modal: true; focus: true
    // The launcher shades itself behind the page (ImpactStage.qml); the
    // popup's own dim snapped on at the click, ahead of that.
    dim: false
    padding: 0
    // While the title or playtime is being edited, Escape belongs to the
    // input (cancel) and a click outside only ends the edit.
    // A lightbox open, Escape belongs to it (the Shortcut above).
    closePolicy: detailsRoot.editingAny
                 ? Popup.NoAutoClose
                 : pageMedia.anyOpen
                   ? Popup.CloseOnPressOutside
                   : Popup.CloseOnEscape | Popup.CloseOnPressOutside

    background: Rectangle {
        color: Theme.bgPanel
        radius: pageMedia.trailerFullscreen ? 0 : 20
        border.color: Theme.borderQuiet
        border.width: pageMedia.trailerFullscreen ? 0 : 1
    }

    // How long the page waits, unseen, before it lands: main.qml sets it to
    // the moment the launcher behind it has gone black (ImpactStage.qml).
    property int enterDelay: 0

    // Lands from a touch larger than its resting size on the black, so
    // it arrives with some weight rather than simply fading up. The fade is
    // kept fairly short so the backdrop does not show through the text.
    enter: Transition {
        SequentialAnimation {
            PropertyAction { property: "opacity"; value: 0.0 }
            PropertyAction { property: "scale"; value: 1.06 }
            PauseAnimation { duration: detailsRoot.enterDelay }
            ParallelAnimation {
                NumberAnimation { property: "opacity"; to: 1.0; duration: 260; easing.type: Easing.OutCubic }
                NumberAnimation { property: "scale"; to: 1.0; duration: 420; easing.type: Easing.OutQuint }
            }
        }
    }

    exit: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; to: 0.0; duration: 180; easing.type: Easing.InCubic }
            NumberAnimation { property: "scale"; to: 0.97; duration: 180; easing.type: Easing.InCubic }
        }
    }

    // ── Reusable bits ───────────────────────────────────────────────────────
    // The Discover page's own pieces (BrowseDetails.qml), so the two pages
    // read as one design.
    component SectionTitle: Text {
        color: Theme.textMuted
        font.pixelSize: 13; font.bold: true; font.letterSpacing: 2
    }

    component ActionButton: Rectangle {
        id: action
        property string label
        property string glyph
        // Draws HeartIcon in the glyph's place.
        property bool heart: false
        // Draws HeartBoxIcon in the glyph's place: shut while `active`, and
        // animated only by playHeartBox(), on the click that sets it.
        property bool heartBox: false
        function playHeartBox() { heartBoxIcon.play() }
        property bool active: false
        property bool focused: false
        property color activeColor: Theme.positiveDim
        property color restColor: Theme.bgActive
        property color hoverColor: Theme.bgEmphasis
        property color ringColor: Theme.focusRing
        property color labelColor: Theme.textPrimary
        property color glyphColor: action.labelColor
        property string iconSource: ""
        property int iconSize: 22
        signal triggered()

        // Pad focus and mouse hover light every action the same way, so the
        // page looks identical whichever one you are holding.
        readonly property bool emphasized:
            (action.focused && detailsRoot.padInControl && detailsRoot.actionsFocused)
            || (actionArea.containsMouse && detailsRoot.mouseInControl)

        height: 50; radius: 8
        width: actionRow.implicitWidth + 36
        // A heart button keeps its own fill when set: the heart turning
        // activeColor (HeartIcon's bloom) is what says it is on.
        color: action.active && !action.heart ? action.activeColor
                             : (action.emphasized ? action.hoverColor : action.restColor)
        border.width: action.emphasized ? 3 : 0
        border.color: action.ringColor
        scale: action.emphasized ? 1.06 : 1.0

        Behavior on color { ColorAnimation { duration: 150 } }
        Behavior on scale { NumberAnimation { duration: 150; easing.type: Easing.OutQuart } }

        Row {
            id: actionRow
            anchors.centerIn: parent
            spacing: 8
            // Degrades to a text-only button if the asset is missing, rather
            // than leaving a blank gap.
            Image {
                anchors.verticalCenter: parent.verticalCenter
                visible: action.iconSource !== "" && status === Image.Ready
                source: action.iconSource
                // Decoded at twice the drawn size so it stays sharp on a
                // scaled display.
                sourceSize.width: action.iconSize * 2
                sourceSize.height: action.iconSize * 2
                width: visible ? action.iconSize : 0
                height: action.iconSize
                fillMode: Image.PreserveAspectFit
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                visible: action.glyph !== ""
                text: action.glyph
                color: action.glyphColor
                font.pixelSize: 18
            }
            HeartIcon {
                anchors.verticalCenter: parent.verticalCenter
                visible: action.heart
                color: action.glyphColor
                activeColor: action.activeColor
                active: action.heart && action.active
                size: 18
                onPopped: heartBurst.play()
            }
            HeartBoxIcon {
                id: heartBoxIcon
                anchors.verticalCenter: parent.verticalCenter
                visible: action.heartBox
                color: action.glyphColor
                active: action.heartBox && action.active
                animateChanges: false
                size: 30
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: action.label
                color: action.labelColor
                font.pixelSize: 12; font.bold: true; font.letterSpacing: 1
            }
        }

        // Comic pop lines off the button's top-left corner as the heart
        // fills -- just outside it, clear of the focus ring.
        ComicBurst {
            id: heartBurst
            x: -4; y: -4
            z: 2
        }

        MouseArea {
            id: actionArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: action.triggered()
        }
    }

    contentItem: Item {
        clip: true

        Flickable {
            id: body
            anchors.fill: parent
            contentWidth: width
            contentHeight: page.height
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: VortexScrollBar { }
            WheelScroller { id: bodyWheel; view: body }

            onContentYChanged: detailsRoot.updateTitleDock()

            Column {
                id: page
                width: body.width
                spacing: 0

                onHeightChanged: detailsRoot.updateTitleDock()

                // ── Hero ────────────────────────────────────────────────────
                // Steam's library header (FrostedHero.qml); what is declared
                // inside goes into its frosted band.
                FrostedHero {
                    id: heroBanner
                    width: parent.width
                    height: Math.max(460, Math.round(body.height * 0.6))
                    heroSource: detailsRoot.heroSource
                    logoSource: detailsRoot.logoSource
                    coverSource: detailsRoot.coverSource
                    artName: detailsRoot.gameData ? (detailsRoot.gameData.name || "") : ""

                    // Double-click the title to rename an owned game. The new
                    // name is what IGDB and SteamGridDB are searched by from
                    // then on; an empty one restores the scanned title.
                    Item {
                        width: parent.width
                        height: titleText.height

                        Text {
                            id: titleText
                            width: Math.min(parent.width, implicitWidth)
                            visible: !detailsRoot.editingTitle
                            text: detailsRoot.gameData ? detailsRoot.gameData.name : ""
                            color: Theme.textPrimary
                            font.pixelSize: 40; font.bold: true
                            elide: Text.ElideRight

                            MouseArea {
                                anchors.fill: parent
                                enabled: detailsRoot.canRename
                                cursorShape: Qt.IBeamCursor
                                onDoubleClicked: detailsRoot.beginRename()
                            }
                        }

                        TextInput {
                            id: titleEdit
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            visible: detailsRoot.editingTitle
                            clip: true
                            color: Theme.textPrimary
                            selectionColor: Theme.accent
                            selectedTextColor: Theme.textInverse
                            font.pixelSize: 40; font.bold: true
                            selectByMouse: true

                            onAccepted: detailsRoot.commitRename()
                            onActiveFocusChanged: {
                                if (!activeFocus && detailsRoot.editingTitle)
                                    detailsRoot.commitRename()
                            }
                            Keys.onEscapePressed: function(event) {
                                detailsRoot.cancelRename()
                                event.accepted = true
                            }

                            // The edit's extent, so it reads as a field rather
                            // than a heading with a cursor in it.
                            Rectangle {
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.top: parent.bottom
                                anchors.topMargin: 2
                                height: 2
                                color: Theme.accent
                            }
                        }
                    }

                    // Play or Check on Steam, the heart, and for an owned game
                    // the two numbers Steam keeps beside its Play button. The
                    // third focus slot sits on the same line at the far right:
                    // Uninstall when owned, Add to Wishlist when not.
                    Item {
                        width: parent.width
                        height: actionBar.height
                        visible: !detailsRoot.uninstallArmed

                        Row {
                            id: actionBar
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 14

                            ActionButton {
                                visible: detailsRoot.isOwned
                                // PLAY, then LAUNCHING on green until the game is up, then QUIT,
                                // which turns red on hover with the icon and label flipped to white.
                                readonly property bool quitHot: detailsRoot.gameRunning && emphasized
                                iconSource: detailsRoot.gameLaunching ? ""
                                          : quitHot ? "assets/quit_hover.png"
                                          : detailsRoot.gameRunning ? "assets/quit.png" : "assets/play.png"
                                iconSize: 14
                                label: detailsRoot.gameLaunching ? "LAUNCHING" : detailsRoot.gameRunning ? "QUIT" : "PLAY"
                                restColor: detailsRoot.gameLaunching ? Theme.positive : Theme.accent
                                hoverColor: detailsRoot.gameLaunching ? Theme.positive
                                          : detailsRoot.gameRunning ? Theme.danger : Theme.accent
                                ringColor: detailsRoot.gameRunning ? Theme.focusRing : Theme.positive
                                labelColor: detailsRoot.gameLaunching || quitHot ? Theme.textPrimary : Theme.textInverse
                                focused: detailsRoot.focusedAction === detailsRoot.actionPlay
                                onTriggered: detailsRoot.playOrQuit()
                            }

                            ActionButton {
                                visible: detailsRoot.hasPlaySlot && !detailsRoot.isOwned
                                // Relative so it survives the module's RESOURCE_PREFIX
                                // rather than hardcoding it.
                                iconSource: "assets/steam.png"
                                label: "CHECK ON STEAM"
                                restColor: Theme.steamBg
                                hoverColor: Theme.steamBgPressed
                                ringColor: Theme.steamAccent
                                focused: detailsRoot.focusedAction === detailsRoot.actionPlay
                                onTriggered: Qt.openUrlExternally(detailsRoot.steamUrl)
                            }

                            // Favourite. There is deliberately no dislike counterpart:
                            // asking someone to rate a game they chose to install is
                            // the wrong question, and repeated instant-quits already
                            // tell the recommender the same thing without asking.
                            // Hearting also clears that behavioural penalty, so this
                            // is how you overrule the model when it gets one wrong.
                            ActionButton {
                                heart: true
                                label: detailsRoot.isFavorite ? "FAVORITED" : "FAVORITE"
                                active: detailsRoot.isFavorite
                                activeColor: Theme.favorite
                                focused: detailsRoot.focusedAction === detailsRoot.actionFavorite
                                onTriggered: if (detailsRoot.gameData)
                                    detailsRoot.api.updatePreference(detailsRoot.gameData.name, 1.0)
                            }

                            Row {
                                anchors.verticalCenter: parent.verticalCenter
                                visible: detailsRoot.isOwned
                                leftPadding: 18
                                spacing: 32

                                Column {
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 3
                                    Text {
                                        text: "LAST PLAYED"
                                        color: Theme.textMuted
                                        font.pixelSize: 12; font.bold: true; font.letterSpacing: 1
                                    }
                                    Text {
                                        text: detailsRoot.gameData && detailsRoot.gameData.lastPlayed
                                              ? detailsRoot.gameData.lastPlayed : "Never"
                                        color: Theme.textSecondary
                                        font.pixelSize: 14
                                    }
                                }

                                // Time actually played -- the session total with idle
                                // taken out -- except for a Steam game showing Steam's
                                // own figure. The caption under YOUR GAME says which.
                                Row {
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 10
                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: String.fromCharCode(0xE823)   // clock
                                        font.family: detailsRoot.iconFont
                                        font.pixelSize: 22
                                        color: Theme.textMuted
                                    }
                                    Column {
                                        anchors.verticalCenter: parent.verticalCenter
                                        spacing: 3
                                        Text {
                                            text: "PLAY TIME"
                                            color: Theme.textMuted
                                            font.pixelSize: 12; font.bold: true; font.letterSpacing: 1
                                        }
                                        // Double-click to enter hours played
                                        // elsewhere: hours, Tab, minutes, Enter.
                                        Text {
                                            visible: !detailsRoot.editingPlaytime
                                            text: detailsRoot.gameData && detailsRoot.gameData.playtime
                                                  ? detailsRoot.gameData.playtime : "0m"
                                            color: Theme.textSecondary
                                            font.pixelSize: 14

                                            MouseArea {
                                                anchors.fill: parent
                                                enabled: detailsRoot.canEditPlaytime
                                                cursorShape: Qt.IBeamCursor
                                                onDoubleClicked: detailsRoot.beginPlaytimeEdit()
                                            }
                                        }

                                        Row {
                                            visible: detailsRoot.editingPlaytime
                                            spacing: 2

                                            TextInput {
                                                id: hoursEdit
                                                width: Math.max(16, contentWidth + 2)
                                                color: Theme.textPrimary
                                                selectionColor: Theme.accent
                                                selectedTextColor: Theme.textInverse
                                                font.pixelSize: 14
                                                selectByMouse: true
                                                validator: IntValidator { bottom: 0; top: 99999 }
                                                KeyNavigation.tab: minutesEdit
                                                onAccepted: detailsRoot.commitPlaytime()
                                                onActiveFocusChanged: {
                                                    if (activeFocus) selectAll()
                                                    else detailsRoot.playtimeFocusLost()
                                                }
                                                Keys.onEscapePressed: function(event) {
                                                    detailsRoot.cancelPlaytime()
                                                    event.accepted = true
                                                }
                                                Rectangle {
                                                    anchors { left: parent.left; right: parent.right; top: parent.bottom; topMargin: 1 }
                                                    height: 2
                                                    color: Theme.accent
                                                }
                                            }
                                            Text {
                                                text: "h "
                                                color: Theme.textSecondary
                                                font.pixelSize: 14
                                            }
                                            TextInput {
                                                id: minutesEdit
                                                width: Math.max(16, contentWidth + 2)
                                                color: Theme.textPrimary
                                                selectionColor: Theme.accent
                                                selectedTextColor: Theme.textInverse
                                                font.pixelSize: 14
                                                selectByMouse: true
                                                maximumLength: 2
                                                validator: IntValidator { bottom: 0; top: 59 }
                                                KeyNavigation.backtab: hoursEdit
                                                KeyNavigation.tab: hoursEdit
                                                onAccepted: detailsRoot.commitPlaytime()
                                                onActiveFocusChanged: {
                                                    if (activeFocus) selectAll()
                                                    else detailsRoot.playtimeFocusLost()
                                                }
                                                Keys.onEscapePressed: function(event) {
                                                    detailsRoot.cancelPlaytime()
                                                    event.accepted = true
                                                }
                                                Rectangle {
                                                    anchors { left: parent.left; right: parent.right; top: parent.bottom; topMargin: 1 }
                                                    height: 2
                                                    color: Theme.accent
                                                }
                                            }
                                            Text {
                                                text: "m"
                                                color: Theme.textSecondary
                                                font.pixelSize: 14
                                            }
                                        }

                                        Text {
                                            visible: detailsRoot.playtimeNote !== ""
                                            text: detailsRoot.playtimeNote
                                            color: Theme.textMuted
                                            font.pixelSize: 12
                                        }
                                    }
                                }
                            }
                        }

                        // Where the game lives, beside the button that takes it
                        // off. The same marks the Library card carries, picked the
                        // same way: Steam by source, EA and Riot by flag, and
                        // anything else is a local install.
                        Item {
                            id: sourceMark
                            anchors {
                                right: uninstallButton.visible ? uninstallButton.left : parent.right
                                rightMargin: uninstallButton.visible ? 16 : 0
                                verticalCenter: parent.verticalCenter
                            }
                            visible: detailsRoot.isOwned && !detailsRoot.uninstallArmed
                            width: 28; height: 28

                            readonly property bool fromSteam:
                                !!detailsRoot.gameData && detailsRoot.gameData.source === "Steam"
                            readonly property bool fromEa:
                                !!detailsRoot.gameData && detailsRoot.gameData.isEa === true
                            readonly property bool fromRiot:
                                !!detailsRoot.gameData && detailsRoot.gameData.isRiot === true
                            readonly property bool fromEpic: detailsRoot.isEpicGame
                            readonly property bool fromSwitch: detailsRoot.isSwitchGame

                            // Decoded at the drawn size, as on the card: the
                            // assets are 256-1000px and alias badly handed over whole.
                            Image {
                                anchors.fill: parent
                                source: sourceMark.fromSteam ? "assets/steam.png"
                                      : sourceMark.fromEpic ? "assets/epic.png"
                                      : sourceMark.fromEa ? "assets/ea.png"
                                      : sourceMark.fromRiot ? "assets/riot.png"
                                      : sourceMark.fromSwitch ? "assets/switch.png"
                                      : "assets/local.png"
                                sourceSize.width: 28
                                sourceSize.height: 28
                                fillMode: Image.PreserveAspectFit
                                smooth: true
                                // local.png is white on transparent; dimmed like the card's.
                                opacity: sourceMark.fromSteam || sourceMark.fromEa
                                         || sourceMark.fromRiot || sourceMark.fromEpic ? 1.0 : 0.7
                            }

                            // Epic's mark opens the game's store page.
                            MouseArea {
                                anchors.fill: parent
                                enabled: sourceMark.fromEpic
                                hoverEnabled: sourceMark.fromEpic
                                cursorShape: sourceMark.fromEpic ? Qt.PointingHandCursor : Qt.ArrowCursor
                                onClicked: detailsRoot.api.openEpicStorePage(detailsRoot.epicAppName)
                            }
                        }

                        // An Epic update Legendary can install. Mouse only, like
                        // the store mark: the pad's slots stay as they were.
                        ActionButton {
                            id: epicUpdateButton
                            anchors {
                                right: sourceMark.left; rightMargin: 16
                                verticalCenter: parent.verticalCenter
                            }
                            visible: uninstallButton.visible && detailsRoot.epicUpdate !== ""
                                     && !detailsRoot.epicUpdating
                            label: "UPDATE"
                            restColor: Theme.epicBg
                            hoverColor: Theme.epicBgPressed
                            ringColor: Theme.epicAccent
                            onTriggered: {
                                detailsRoot.api.logEpic("EpicUpdate", "UPDATE pressed for "
                                                        + detailsRoot.gameData.name)
                                detailsRoot.api.updateEpicGame(detailsRoot.epicAppName)
                            }
                        }

                        // Steam games hand off to Steam; a local one arms the confirm.
                        ActionButton {
                            id: uninstallButton
                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                            visible: detailsRoot.isOwned && !detailsRoot.uninstallArmed
                                     && !detailsRoot.isSwitchGame
                            // The lid lifts on hover or pad focus. The two PNGs
                            // carry dangerRest and dangerIcon baked in.
                            iconSource: emphasized ? "assets/trash_open.png" : "assets/trash.png"
                            label: "UNINSTALL"
                            hoverColor: Theme.dangerBg
                            focused: detailsRoot.focusedAction === detailsRoot.actionUninstall
                            onTriggered: detailsRoot.requestUninstall()
                        }

                        // Saving a game is purely a bookmark: it never feeds or
                        // filters the recommender, so the pick keeps appearing in
                        // Discover with a cart marker.
                        ActionButton {
                            id: wishlistButton
                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                            visible: !detailsRoot.isOwned
                            heartBox: true
                            label: detailsRoot.isWishlisted ? "WISHLISTED" : "ADD TO WISHLIST"
                            active: detailsRoot.isWishlisted
                            focused: detailsRoot.focusedAction === detailsRoot.actionUninstall
                            onTriggered: detailsRoot.toggleWishlist()
                        }
                    }

                    // Confirm step — a local uninstall deletes the game's folder
                    // off the disk, so it is never one click. Steam games skip this.
                    Row {
                        spacing: 14
                        visible: detailsRoot.uninstallArmed

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "Delete this game's files from disk?"
                            color: Theme.dangerText
                            font.pixelSize: 16
                        }

                        ActionButton {
                            label: "DELETE"
                            restColor: Theme.dangerRest
                            hoverColor: Theme.danger
                            focused: detailsRoot.armedChoice === detailsRoot.armedDelete
                            onTriggered: detailsRoot.confirmUninstall()
                        }

                        ActionButton {
                            label: "CANCEL"
                            hoverColor: Theme.bgInert
                            labelColor: Theme.textBody
                            focused: detailsRoot.armedChoice === detailsRoot.armedCancel
                            onTriggered: detailsRoot.cancelUninstall()
                        }
                    }
                }

                // ── Body ────────────────────────────────────────────────────
                Column {
                    id: content
                    x: 40
                    width: parent.width - 80
                    topPadding: 20
                    bottomPadding: 50
                    spacing: 40

                    Flow {
                        width: parent.width
                        spacing: 8
                        visible: genreRepeater.count > 0
                        Repeater {
                            id: genreRepeater
                            // The row carries genres pre-joined.
                            model: {
                                const g = detailsRoot.gameData ? detailsRoot.gameData.genres : ""
                                if (!g || g === "Unknown") return []
                                return String(g).split(",")
                                    .map(function (part) { return part.trim() })
                                    .filter(function (part) { return part !== "" })
                            }
                            delegate: GlassChip {
                                required property string modelData
                                label: modelData
                            }
                        }
                    }

                    // Your game — where it lives, and how its playtime was counted.
                    // Not for an unowned pick, which has neither.
                    Column {
                        id: yourGame
                        width: parent.width
                        spacing: 14
                        visible: detailsRoot.isOwned

                        // The install's size, counted by the bridge off the UI
                        // thread. -1 until the first answer; a reopen shows the
                        // last answer at once and swaps in the fresh one.
                        property double sizeBytes: -1
                        property bool sizeCounting: false

                        function askSize() {
                            yourGame.sizeBytes = -1
                            yourGame.sizeCounting = false
                            if (!detailsRoot.api || pathBox.installDir === "")
                                return
                            yourGame.sizeBytes = detailsRoot.api.requestInstallSize(pathBox.installDir)
                            yourGame.sizeCounting = true
                        }

                        function formatSize(bytes) {
                            const units = ["B", "KB", "MB", "GB", "TB"]
                            let v = bytes, i = 0
                            while (v >= 1024 && i < units.length - 1) { v /= 1024; i++ }
                            return (i === 0 ? String(v) : v.toFixed(v >= 100 ? 0 : 1)) + " " + units[i]
                        }

                        Connections {
                            target: detailsRoot.api
                            function onInstallSizeReady(installDir, bytes) {
                                if (installDir !== pathBox.installDir) return
                                yourGame.sizeCounting = false
                                yourGame.sizeBytes = bytes
                            }
                        }

                        SectionTitle { text: "GAME PATH" }

                        // A Steam game showing Steam's own figure arrives with
                        // nothing deducted, so say which kind the band's number
                        // is rather than leave the reader to guess.
                        Text {
                            visible: !!detailsRoot.gameData
                                     && detailsRoot.gameData.idleSeconds !== undefined
                                     && detailsRoot.gameData.idleSeconds > 0
                            text: !detailsRoot.gameData ? ""
                                  : detailsRoot.gameData.idleDeducted
                                    ? detailsRoot.gameData.idleTime + " idle, taken out of "
                                      + detailsRoot.gameData.totalPlaytime + " total"
                                    : detailsRoot.gameData.idleTime + " idle observed by Vortex"
                            color: Theme.textMuted
                            font.pixelSize: 14
                        }

                        // Installed under a Steam Family member's licence: say whose.
                        Text {
                            visible: !!detailsRoot.gameData && detailsRoot.gameData.familyShared === true
                            text: {
                                if (!detailsRoot.gameData || !detailsRoot.api) return ""
                                const name = detailsRoot.api.familyMembers[detailsRoot.gameData.sharedById || ""]
                                return name ? "Shared by " + name + " through Steam Family"
                                            : "Shared through Steam Family"
                            }
                            color: Theme.steamAccent
                            font.pixelSize: 14
                        }

                        Rectangle {
                            id: pathBox
                            // Unowned discovery picks carry no install path at all,
                            // so test the key, not just the map.
                            readonly property string installDir:
                                detailsRoot.gameData && detailsRoot.gameData.installDir
                                    ? detailsRoot.gameData.installDir : ""

                            // Local games get the folder + dropdown button; the
                            // exe is ours to choose only when we found it ourselves.
                            readonly property bool isLocal: detailsRoot.isLocalGame && pathBox.installDir !== ""
                            onInstallDirChanged: yourGame.askSize()

                            // Folder actions belong to the Library tab only; opened from
                            // Favorites, Played, Recommendations or Wishlist the box is a
                            // plain readout.
                            readonly property bool inLibrary: detailsRoot.launchOrigin === "Library"

                            // The exe Play runs, as a bare filename for the menu.
                            readonly property string exeName: {
                                const p = detailsRoot.exeOverride
                                          || (detailsRoot.gameData && detailsRoot.gameData.gamePath) || ""
                                const cut = Math.max(p.lastIndexOf("/"), p.lastIndexOf(String.fromCharCode(92)))
                                return p.substring(cut + 1)
                            }

                            // Room kept clear on the right for whichever folder
                            // buttons are showing.
                            readonly property real actionsWidth:
                                localActions.visible ? localActions.width + 24
                                : openFolderButton.visible ? openFolderButton.width + 24 : 20

                            width: Math.min(parent.width, 700); height: 55; color: Theme.bgRaised; radius: 8; border.color: Theme.borderQuiet
                            Text {
                                anchors { left: parent.left; verticalCenter: parent.verticalCenter; leftMargin: 20 }
                                text: pathBox.installDir !== ""
                                      ? pathBox.installDir
                                      : (detailsRoot.isOwned ? "Unknown Path" : "Not installed")
                                color: Theme.textSecondary; font.pixelSize: 15; font.italic: true
                                elide: Text.ElideMiddle
                                // Stop short of the size and the buttons so the
                                // path never runs under them.
                                width: pathBox.width - 20 - pathBox.actionsWidth
                                       - (sizeLabel.visible ? sizeLabel.implicitWidth + 16 : 0)
                            }

                            // Size on disk, right-aligned beside the buttons.
                            Text {
                                id: sizeLabel
                                anchors { right: parent.right; rightMargin: pathBox.actionsWidth
                                          verticalCenter: parent.verticalCenter }
                                visible: pathBox.installDir !== ""
                                         && (yourGame.sizeBytes >= 0 || yourGame.sizeCounting)
                                text: yourGame.sizeBytes >= 0
                                      ? yourGame.formatSize(yourGame.sizeBytes)
                                      : "Calculating…"
                                color: Theme.textMuted
                                font.pixelSize: 14
                            }

                            // ── Local: one rounded button, folder | chevron ─────────
                            // A single outlined split button. The folder half opens
                            // Explorer and the chevron half the menu, with a divider
                            // between them; hovering either lights the whole button,
                            // and only the icon under the cursor turns white.
                            Rectangle {
                                id: localActions
                                readonly property bool lit: folderZoneArea.containsMouse || chevronZone.lit
                                visible: pathBox.isLocal && pathBox.inLibrary
                                anchors { right: parent.right; verticalCenter: parent.verticalCenter; rightMargin: 10 }
                                // Hugs the icons: ~7px of padding on every side.
                                width: 52; height: 30; radius: 6
                                color: localActions.lit ? Theme.bgEmphasis : "transparent"
                                border.width: 1
                                border.color: localActions.lit ? Theme.borderStrong : Theme.borderQuiet
                                Behavior on color { ColorAnimation { duration: 150 } }
                                Behavior on border.color { ColorAnimation { duration: 150 } }

                                Item {
                                    id: folderZone
                                    anchors { left: parent.left; top: parent.top; bottom: parent.bottom }
                                    width: 30
                                    FolderIcon {
                                        anchors { left: parent.left; leftMargin: 7; verticalCenter: parent.verticalCenter }
                                        size: 20
                                        color: folderZoneArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                        Behavior on color { ColorAnimation { duration: 150 } }
                                    }
                                    MouseArea {
                                        id: folderZoneArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: if (detailsRoot.api) detailsRoot.api.openInstallFolder(pathBox.installDir)
                                    }
                                    ToolTip.visible: folderZoneArea.containsMouse
                                    ToolTip.delay: 400
                                    ToolTip.text: "Open in Explorer"
                                }

                                // Full-height divider between the two halves, in the
                                // outline's colour so it brightens with it on hover.
                                Rectangle {
                                    id: splitRule
                                    anchors { left: folderZone.right; top: parent.top; bottom: parent.bottom
                                              topMargin: 1; bottomMargin: 1 }
                                    width: 1
                                    color: localActions.border.color
                                }

                                Item {
                                    id: chevronZone
                                    readonly property bool lit: chevronArea.containsMouse || exeMenu.shown
                                    anchors { left: splitRule.right; right: parent.right
                                              top: parent.top; bottom: parent.bottom }
                                    Text {
                                        anchors.centerIn: parent
                                        text: String.fromCharCode(0xE70D)
                                        font.family: detailsRoot.iconFont
                                        font.pixelSize: 10
                                        color: chevronZone.lit ? Theme.textPrimary : Theme.textMuted
                                        rotation: exeMenu.shown ? 180 : 0
                                        Behavior on color { ColorAnimation { duration: 150 } }
                                        Behavior on rotation { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
                                    }
                                    MouseArea {
                                        id: chevronArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: exeMenu.open()
                                    }
                                }
                            }

                            // ── Local: the dropdown ──────────────────────────────────
                            Popup {
                                id: exeMenu
                                // True from the moment it starts opening until it starts
                                // closing, so the chevron turns with the menu, not after.
                                property bool shown: false
                                property point backdropAt: Qt.point(0, 0)
                                onAboutToShow: {
                                    exeMenu.shown = true
                                    // Where the menu sits on the page, for the frosted backdrop's capture.
                                    exeMenu.backdropAt = pathBox.mapToItem(detailsRoot.contentItem, exeMenu.x, exeMenu.y)
                                }
                                onAboutToHide: exeMenu.shown = false

                                x: pathBox.width - exeMenu.width
                                y: pathBox.height + 6
                                width: 260
                                padding: 6
                                transformOrigin: Popup.TopRight

                                // Modal so the click that closes it is consumed -- a press
                                // on the chevron then shuts the menu instead of reopening it.
                                modal: true
                                dim: false
                                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

                                enter: Transition {
                                    ParallelAnimation {
                                        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 160; easing.type: Easing.OutCubic }
                                        NumberAnimation { property: "scale"; from: 0.94; to: 1; duration: 160; easing.type: Easing.OutCubic }
                                    }
                                }
                                exit: Transition {
                                    ParallelAnimation {
                                        NumberAnimation { property: "opacity"; to: 0; duration: 110; easing.type: Easing.InCubic }
                                        NumberAnimation { property: "scale"; to: 0.97; duration: 110; easing.type: Easing.InCubic }
                                    }
                                }

                                // Frosted glass, the same recipe as TileMenu: the page under the
                                // menu, blurred, with a light tint so the row has something to sit
                                // on. The capture reaches a blur radius past every edge (a blur's rim
                                // samples beyond what it blurs) and is cut back to the rounded shape.
                                background: Item {
                                    id: exeMenuGlass
                                    readonly property real pad: exeMenuBlur.blurMax

                                    Rectangle {
                                        id: exeMenuMask
                                        anchors.fill: parent
                                        radius: 10
                                        visible: false
                                        layer.enabled: true
                                    }

                                    Item {
                                        anchors.fill: parent
                                        layer.enabled: true
                                        layer.effect: MultiEffect {
                                            maskEnabled: true
                                            maskSource: exeMenuMask
                                        }

                                        // The page's own fill: the capture is of its content only, so
                                        // without this the sharp page would show through the blur.
                                        Rectangle { anchors.fill: parent; color: Theme.bgPanel }

                                        ShaderEffectSource {
                                            id: exeMenuSource
                                            x: -exeMenuGlass.pad; y: -exeMenuGlass.pad
                                            width: exeMenuGlass.width + 2 * exeMenuGlass.pad
                                            height: exeMenuGlass.height + 2 * exeMenuGlass.pad
                                            visible: false
                                            sourceItem: detailsRoot.contentItem
                                            sourceRect: Qt.rect(exeMenu.backdropAt.x - exeMenuGlass.pad,
                                                                exeMenu.backdropAt.y - exeMenuGlass.pad,
                                                                exeMenuSource.width, exeMenuSource.height)
                                            live: exeMenu.visible
                                        }
                                        MultiEffect {
                                            id: exeMenuBlur
                                            anchors.fill: exeMenuSource
                                            source: exeMenuSource
                                            autoPaddingEnabled: false
                                            blurEnabled: true
                                            blur: 0.8
                                            blurMax: 16
                                        }

                                        Rectangle {
                                            anchors.fill: parent
                                            color: Qt.alpha(Theme.bgSurface, 0.45)
                                        }
                                    }

                                    Rectangle {
                                        anchors.fill: parent
                                        radius: 10
                                        color: "transparent"
                                        border.color: Theme.borderControl
                                        border.width: 1
                                    }
                                }

                                contentItem: Column {
                                    Rectangle {
                                        id: changeExeRow
                                        width: exeMenu.availableWidth
                                        height: 52
                                        radius: 6
                                        color: changeExeArea.containsMouse ? Qt.alpha(Theme.bgActive, 0.7) : "transparent"
                                        Behavior on color { ColorAnimation { duration: 120 } }

                                        Row {
                                            anchors { left: parent.left; leftMargin: 12; verticalCenter: parent.verticalCenter }
                                            spacing: 12

                                            Text {
                                                anchors.verticalCenter: parent.verticalCenter
                                                text: String.fromCharCode(0xE7AC)   // "Open with"
                                                font.family: detailsRoot.iconFont
                                                font.pixelSize: 16
                                                color: changeExeArea.containsMouse ? Theme.textPrimary : Theme.textSecondary
                                                Behavior on color { ColorAnimation { duration: 120 } }
                                            }
                                            Column {
                                                anchors.verticalCenter: parent.verticalCenter
                                                spacing: 2
                                                Text {
                                                    text: "Change executable"
                                                    color: Theme.textBody
                                                    font.pixelSize: 14
                                                }
                                                Text {
                                                    width: changeExeRow.width - 52
                                                    visible: pathBox.exeName !== ""
                                                    text: pathBox.exeName
                                                    color: Theme.textFaint
                                                    font.pixelSize: 12
                                                    elide: Text.ElideMiddle
                                                }
                                            }
                                        }
                                        MouseArea {
                                            id: changeExeArea
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                exeMenu.close()
                                                exeDialog.open()
                                            }
                                        }
                                    }
                                }
                            }

                            FileDialog {
                                id: exeDialog
                                title: "Choose game executable"
                                nameFilters: ["Executables (*.exe)"]
                                currentFolder: pathBox.installDir !== ""
                                    ? "file:///" + pathBox.installDir.split(String.fromCharCode(92)).join("/")
                                    : ""
                                onAccepted: {
                                    if (!detailsRoot.api) return
                                    const p = detailsRoot.api.setGameExecutable(pathBox.installDir,
                                                                                String(exeDialog.selectedFile))
                                    if (p !== "") detailsRoot.exeOverride = p
                                }
                            }

                            // ── Steam / other: the single folder button ──────────────
                            Rectangle {
                                id: openFolderButton
                                anchors { right: parent.right; verticalCenter: parent.verticalCenter; rightMargin: 10 }
                                visible: pathBox.installDir !== "" && !pathBox.isLocal && pathBox.inLibrary
                                width: 36; height: 36; radius: 6
                                color: openFolderArea.containsMouse ? Theme.bgEmphasis : "transparent"
                                border.width: 1
                                border.color: openFolderArea.containsMouse ? Theme.borderStrong : "transparent"

                                Behavior on color { ColorAnimation { duration: 150 } }
                                Behavior on border.color { ColorAnimation { duration: 150 } }

                                FolderIcon {
                                    anchors.centerIn: parent
                                    size: 20
                                    color: openFolderArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                    Behavior on color { ColorAnimation { duration: 150 } }
                                }
                                MouseArea {
                                    id: openFolderArea
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: if (detailsRoot.api) detailsRoot.api.openInstallFolder(pathBox.installDir)
                                }
                                ToolTip.visible: openFolderArea.containsMouse
                                ToolTip.delay: 400
                                ToolTip.text: "Open in Explorer"
                            }
                        }

                        // ── Switch: the emulator PLAY starts it in ──────────────
                        // Mouse only, like the store mark and UPDATE.
                        SectionTitle {
                            visible: switchPick.visible
                            text: "EMULATOR"
                        }

                        Flow {
                            id: switchPick
                            width: Math.min(parent.width, 700)
                            spacing: 8
                            visible: detailsRoot.isSwitchGame && pathBox.inLibrary

                            // This game's own pick, "" for the default. A binding on
                            // the game itself: refreshed by hand off another property's
                            // change, it could read that property before it had moved
                            // and show Default over a saved choice.
                            property int revision: 0
                            readonly property string chosen: {
                                switchPick.revision
                                const g = detailsRoot.gameData
                                return (detailsRoot.api && g && g.source === "Switch")
                                    ? detailsRoot.api.gameSwitchEmulator(g.installDir || "") : ""
                            }

                            function refresh() { switchPick.revision++ }

                            Connections {
                                target: detailsRoot.api
                                function onSwitchEmulatorsChanged() { switchPick.refresh() }
                            }

                            readonly property var choices: {
                                const list = detailsRoot.api ? detailsRoot.api.switchEmulators : []
                                const named = function (e) { return e.brand + (e.version ? " " + e.version : "") }
                                let fallback = ""
                                for (let i = 0; i < list.length; ++i)
                                    if (list[i].isDefault) fallback = named(list[i])
                                const out = [{ id: "", label: fallback !== "" ? "Default (" + fallback + ")" : "Default" }]
                                for (let i = 0; i < list.length; ++i)
                                    out.push({ id: list[i].id, label: named(list[i]) })
                                return out
                            }

                            Repeater {
                                model: switchPick.choices
                                delegate: Rectangle {
                                    id: choiceChip
                                    required property var modelData
                                    readonly property bool selected: switchPick.chosen === choiceChip.modelData.id
                                    width: choiceText.implicitWidth + 32
                                    height: 34; radius: 17
                                    color: choiceChip.selected ? Theme.accent
                                         : (choiceArea.containsMouse ? Theme.bgEmphasis : Theme.bgRaised)
                                    border.color: choiceChip.selected ? Theme.focusRing : Theme.borderControl
                                    Behavior on color { ColorAnimation { duration: 150 } }

                                    Text {
                                        id: choiceText
                                        anchors.centerIn: parent
                                        text: choiceChip.modelData.label
                                        font.pixelSize: 13
                                        color: choiceChip.selected ? Theme.textInverse : Theme.textSecondary
                                    }
                                    MouseArea {
                                        id: choiceArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (!detailsRoot.api) return
                                            detailsRoot.api.setGameSwitchEmulator(pathBox.installDir,
                                                                                  choiceChip.modelData.id)
                                            switchPick.refresh()
                                        }
                                    }
                                }
                            }
                        }

                        Text {
                            visible: switchPick.visible && switchPick.choices.length <= 1
                            text: "No Switch emulator set up yet. Add one in Settings, under Emulators."
                            color: Theme.textMuted
                            font.pixelSize: 14
                        }
                    }

                    // ── SHOW MORE ──────────────────────────────────────────
                    // A white rule across the page with the button on its
                    // middle. Everything IGDB and Steam know about the game
                    // folds away below it.
                    Item {
                        id: moreDivider
                        width: parent.width
                        // Room above and below the pill for its shadow.
                        height: moreButton.height + 24

                        // The rule. Fades out over its last few percent at
                        // each end rather than stopping square.
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width
                            height: 2
                            radius: 1
                            gradient: Gradient {
                                orientation: Gradient.Horizontal
                                GradientStop { position: 0.0;  color: "#00FFFFFF" }
                                GradientStop { position: 0.06; color: "#E6FFFFFF" }
                                GradientStop { position: 0.94; color: "#E6FFFFFF" }
                                GradientStop { position: 1.0;  color: "#00FFFFFF" }
                            }
                        }

                        Item {
                            id: moreButton
                            readonly property bool hovered: moreArea.containsMouse && detailsRoot.mouseInControl

                            anchors.centerIn: parent
                            width: moreRow.implicitWidth + 44
                            height: 40
                            scale: moreArea.pressed ? 0.97 : (moreButton.hovered ? 1.05 : 1.0)
                            Behavior on scale { NumberAnimation { duration: 160; easing.type: Easing.OutQuart } }

                            // The pill: white, shading to a cool grey at the
                            // bottom, lit a touch brighter on hover, and lifted
                            // off the rule by a soft drop shadow.
                            Rectangle {
                                id: morePill
                                anchors.fill: parent
                                radius: height / 2
                                border.width: 1
                                border.color: "#FFFFFF"
                                gradient: Gradient {
                                    GradientStop { position: 0.0; color: "#FFFFFF" }
                                    GradientStop {
                                        position: 1.0
                                        color: moreButton.hovered ? "#E9ECF1" : "#CDD2DA"
                                    }
                                }
                                layer.enabled: true
                                layer.effect: MultiEffect {
                                    shadowEnabled: true
                                    shadowColor: "#B3000000"
                                    shadowBlur: moreButton.hovered ? 1.0 : 0.7
                                    shadowVerticalOffset: moreButton.hovered ? 6 : 4
                                    shadowHorizontalOffset: 0
                                    autoPaddingEnabled: true
                                }
                            }

                            Row {
                                id: moreRow
                                anchors.centerIn: parent
                                spacing: 10

                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: detailsRoot.metadataExpanded ? "SHOW LESS" : "SHOW MORE"
                                    color: "#15181E"
                                    font.pixelSize: 12; font.bold: true; font.letterSpacing: 1.5
                                }

                                // The arrow flips over as the sections open
                                // and fold, and nods toward where it will take
                                // you while the pointer is on the button.
                                Item {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 14; height: 14

                                    Text {
                                        id: moreArrow
                                        anchors.centerIn: parent
                                        text: String.fromCharCode(0xE70D)   // chevron down
                                        font.family: detailsRoot.iconFont
                                        font.pixelSize: 12
                                        color: "#15181E"
                                        rotation: detailsRoot.metadataExpanded ? 180 : 0
                                        Behavior on rotation {
                                            NumberAnimation { duration: 380; easing.type: Easing.OutBack }
                                        }

                                        property real nod: 0
                                        transform: Translate {
                                            y: detailsRoot.metadataExpanded ? -moreArrow.nod : moreArrow.nod
                                        }
                                        SequentialAnimation on nod {
                                            running: moreButton.hovered
                                            loops: Animation.Infinite
                                            alwaysRunToEnd: true
                                            NumberAnimation { from: 0; to: 3; duration: 260; easing.type: Easing.OutQuad }
                                            NumberAnimation { from: 3; to: 0; duration: 260; easing.type: Easing.InQuad }
                                            PauseAnimation { duration: 180 }
                                        }
                                    }
                                }
                            }

                            MouseArea {
                                id: moreArea
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: detailsRoot.metadataExpanded = !detailsRoot.metadataExpanded
                            }
                        }
                    }

                    // The folded sections. The height runs between nothing and
                    // the column's own, clipped, so they slide open under the
                    // rule; out of the layout entirely while shut, so the
                    // page's spacing leaves no gap below the button.
                    //
                    // Wider than the column by popRoom on each side: the
                    // trailer and screenshot rows let a hovered card grow past
                    // their edges, which a clip at the column's own width
                    // would cut off.
                    Item {
                        id: moreSections
                        readonly property int popRoom: 16
                        x: -moreSections.popRoom
                        width: parent.width + 2 * moreSections.popRoom
                        height: detailsRoot.metadataExpanded ? moreColumn.implicitHeight : 0
                        visible: height > 0
                        clip: true
                        opacity: detailsRoot.metadataExpanded ? 1.0 : 0.0
                        Behavior on height { NumberAnimation { duration: 450; easing.type: Easing.OutCubic } }
                        Behavior on opacity { NumberAnimation { duration: 300; easing.type: Easing.OutCubic } }

                        Column {
                            id: moreColumn
                            x: moreSections.popRoom
                            width: parent.width - 2 * moreSections.popRoom
                            spacing: 40

                            // About -- IGDB's, so it waits for the answer.
                            AboutSection {
                                id: aboutSection
                                width: parent.width
                                details: detailsRoot.details
                                padFocused: pageFocus.zone === "about" && detailsRoot.padInControl
                                visible: !detailsRoot.loading && aboutSection.hasContent
                                opacity: detailsRoot.revealAt(0)
                                transform: Translate { y: 16 * (1 - detailsRoot.revealAt(0)) }
                            }

                            // Details. The library row answers wherever IGDB has
                            // nothing, so this shows straight away and fills in.
                            FactsSection {
                                id: factsSection
                                width: parent.width
                                details: detailsRoot.details
                                row: detailsRoot.gameData
                                visible: factsSection.facts.length > 0
                                padFocused: pageFocus.zone === "facts" && detailsRoot.padInControl
                            }

                            // Trailers
                            TrailerStrip {
                                id: trailerStrip
                                width: parent.width
                                focusedIndex: pageFocus.zone === "trailers" ? pageFocus.trailerIndex : -1
                                trailers: pageMedia.trailers
                                mouseInControl: detailsRoot.mouseInControl
                                visible: !detailsRoot.loading && pageMedia.trailers.length > 0
                                opacity: detailsRoot.revealAt(1)
                                transform: Translate { y: 16 * (1 - detailsRoot.revealAt(1)) }
                                onPicked: (index) => pageMedia.openTrailer(index)
                            }

                            // Screenshots
                            ScreenshotStrip {
                                id: screenshotStrip
                                width: parent.width
                                focusedIndex: pageFocus.zone === "screenshots" ? pageFocus.shotIndex : -1
                                screenshots: pageMedia.screenshots
                                mouseInControl: detailsRoot.mouseInControl
                                visible: !detailsRoot.loading && pageMedia.screenshots.length > 0
                                opacity: detailsRoot.revealAt(2)
                                transform: Translate { y: 16 * (1 - detailsRoot.revealAt(2)) }
                                onPicked: (index) => pageMedia.openScreenshot(index)
                            }

                            // Reviews. Steam's off the library's own app id, so a
                            // Steam game has them even when IGDB has no answer.
                            ReviewsSection {
                                id: reviewsSection
                                width: parent.width
                                api: detailsRoot.api
                                mouseInControl: detailsRoot.mouseInControl
                                focusedIndex: pageFocus.zone === "reviews" ? pageFocus.reviewIndex : -1
                                details: detailsRoot.details
                                reviews: detailsRoot.reviews
                                visible: !detailsRoot.loading
                                opacity: detailsRoot.revealAt(3)
                                transform: Translate { y: 16 * (1 - detailsRoot.revealAt(3)) }
                            }
                        }
                    }
                }
            }
        }

        // ── Sticky title ────────────────────────────────────────────────────
        // Slides in once the page's own title has scrolled away, and stays
        // pinned until it scrolls back. Under CLOSE.
        Rectangle {
            id: stickyHeader
            width: parent.width
            height: 84
            y: detailsRoot.titleDocked ? 0 : -12
            opacity: detailsRoot.titleDocked ? 1.0 : 0.0
            visible: opacity > 0
            color: Theme.bgPanel
            radius: 20

            Behavior on y { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
            Behavior on opacity { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }

            // Squares off the bottom corners; only the top follows the popup.
            Rectangle {
                anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                height: parent.radius
                color: parent.color
            }

            // The banner, blurred and tinted, as a translucent pane.
            BannerGlass {
                source: heroBanner.glassSource
                radius: stickyHeader.radius
            }

            Rectangle {
                anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                height: 1
                color: Theme.borderQuiet
            }

            // Keeps clicks off the content underneath. Outside the Flickable,
            // so the wheel is passed on by hand.
            MouseArea {
                anchors.fill: parent
                onWheel: (wheel) => bodyWheel.take(wheel)
            }

            Text {
                anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter
                          leftMargin: 40; rightMargin: 40 + 44 + 20 }
                text: detailsRoot.gameData ? detailsRoot.gameData.name : ""
                color: Theme.textPrimary
                font.pixelSize: 24; font.bold: true
                elide: Text.ElideRight
            }
        }

        // CLOSE — outside the Flickable so it stays put while the page scrolls.
        // Mouse-only; the pad already has Back for this, so it stays off the
        // focus run.
        Rectangle {
            id: closeButton
            readonly property bool emphasized:
                closeArea.containsMouse && detailsRoot.mouseInControl

            anchors { top: parent.top; right: parent.right; margins: 20 }
            width: 44; height: 44; radius: 10
            color: closeButton.emphasized ? "#B32A2A2A" : "#80000000"
            border.width: closeButton.emphasized ? 2 : 1
            border.color: closeButton.emphasized ? Theme.focusRing : Theme.borderControl
            scale: closeButton.emphasized ? 1.1 : 1.0

            Behavior on color { ColorAnimation { duration: 150 } }
            Behavior on scale { NumberAnimation { duration: 150; easing.type: Easing.OutQuart } }

            // White X, decoded at twice the drawn size.
            Image {
                anchors.centerIn: parent
                width: 20; height: 20
                source: "assets/close.png"
                sourceSize.width: 40
                sourceSize.height: 40
                fillMode: Image.PreserveAspectFit
                smooth: true
            }
            MouseArea {
                id: closeArea
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: detailsRoot.close()
            }
        }

        // ── Lightboxes ──────────────────────────────────────────────────────
        // Over everything, CLOSE included; see DetailsMedia.qml.
        ScreenshotLightbox {
            anchors.fill: parent
            media: pageMedia
        }
        TrailerLightbox {
            anchors.fill: parent
            media: pageMedia
            api: detailsRoot.api
            pageVisible: detailsRoot.visible
        }
    }
}
