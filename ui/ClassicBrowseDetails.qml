pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Vortex

// The page a Browse result opens on, and since recommendations moved here, the
// page a Recommendations card opens on too. Browse mode is for reading: the
// description, the facts, screenshots and what players thought, with the three
// ways to keep a game -- played, hearted, wishlisted -- as the only actions.
//
// Recommendation mode (openForGame) is the same page with what GameDetails
// offered on top: Play or Check on Steam, uninstall behind a confirm for local
// games, and the playtime and install path of an owned pick. It opens on the
// recommendation's own row and fills in from IGDB once the bridge has resolved
// the name to an id.
Popup {
    id: browseRoot

    property var api: vortexApi
    property var pad: controller
    readonly property bool padInControl: browseRoot.pad ? browseRoot.pad.padInControl : false
    readonly property bool mouseInControl: !browseRoot.padInControl

    readonly property var details: browseRoot.api && browseRoot.api.browseDetails
                                   ? browseRoot.api.browseDetails : ({})
    readonly property var reviews: browseRoot.api && browseRoot.api.browseReviews
                                   ? browseRoot.api.browseReviews : ({})
    readonly property bool loading: !!browseRoot.api && browseRoot.api.browseDetailsLoading
    readonly property bool owned: !!browseRoot.details.ownedName

    // The body's sections fade and drift up into place once IGDB answers,
    // one after another, rather than all popping in at once. 0 while loading,
    // run up to 1 when the answer lands; revealAt() staggers it per section.
    property real reveal: 1.0
    onLoadingChanged: {
        revealAnim.stop()
        if (browseRoot.loading) browseRoot.reveal = 0.0
        else revealAnim.start()
    }
    NumberAnimation {
        id: revealAnim
        target: browseRoot; property: "reveal"
        from: 0.0; to: 1.0; duration: 750
    }
    function revealAt(index) {
        const t = Math.max(0, Math.min(1, (browseRoot.reveal - index * 0.12) / 0.55))
        return 1 - Math.pow(1 - t, 3)
    }

    // ── Recommendation mode ─────────────────────────────────────────────────
    property bool fromRecommendation: false
    // The card's own spelling, which is what the library, hearts, the wishlist
    // and the played ledger are keyed on -- IGDB's name can differ from it.
    property string gameName: ""
    // Which surface opened the page, so a launch can be attributed to it.
    property string launchOrigin: "Recommendations"
    // The install folder of the card that was opened, "" when it has none.
    property string gameDir: ""
    // The library or recommendation row behind the page. Kept live by the
    // Connections below, the way GameDetails keeps its gameData.
    property var gameRow: null

    readonly property bool isOwned: browseRoot.fromRecommendation
        ? (!!browseRoot.gameRow && browseRoot.gameRow.matched !== false)
        : browseRoot.owned
    // Owned on Steam but not installed (the Library's NOT INSTALLED toggle):
    // not playable, not something to wishlist, but one click from installing.
    readonly property bool notInstalled:
        browseRoot.fromRecommendation && !!browseRoot.gameRow
        && browseRoot.gameRow.notInstalled === true
    readonly property bool isLocalGame:
        browseRoot.fromRecommendation && !!browseRoot.gameRow
        && browseRoot.gameRow.source === "Local"
    // Uninstalled by Vortex itself, for good: a local game, an emulated one, and
    // an Epic game Legendary installed. Steam and the Epic launcher remove theirs.
    readonly property bool deletesFiles:
        browseRoot.isLocalGame
        || (browseRoot.fromRecommendation && !!browseRoot.gameRow && !!browseRoot.gameRow.source
            && browseRoot.gameRow.source !== "Steam"
            && (browseRoot.gameRow.source !== "Epic" || browseRoot.gameRow.epicViaLegendary === true))

    // INSTALL asks main.qml for the drive picker, which lives there because
    // the library cards open it too.
    signal installRequested(int appid, string name, string cover)
    // The same for an Epic game, keyed by Epic's app name.
    signal epicInstallRequested(string appName, string name, string cover, string thirdParty)

    // An Epic row (owned, not installed): installs go through Legendary and are
    // keyed by app name rather than a Steam appid.
    readonly property bool isEpic:
        browseRoot.fromRecommendation && !!browseRoot.gameRow && browseRoot.gameRow.source === "Epic"
    readonly property string epicAppName:
        browseRoot.isEpic ? (browseRoot.gameRow.epicAppName || "") : ""

    // The download, once one is under way: see VortexBridge::steamInstalls
    // and epicInstalls.
    readonly property var installStatus:
        !browseRoot.api ? null
        : browseRoot.isEpic
            ? (browseRoot.epicAppName !== "" ? (browseRoot.api.epicInstalls[browseRoot.epicAppName] || null) : null)
        : browseRoot.steamAppId > 0
            ? (browseRoot.api.steamInstalls[String(browseRoot.steamAppId)] || null) : null
    // Still downloading, so the close button beside INSTALLING can stop it.
    readonly property bool canCancel:
        !!browseRoot.installStatus && browseRoot.installStatus.state !== "done"

    function cancelInstall() {
        if (!browseRoot.canCancel)
            return
        if (browseRoot.isEpic)
            browseRoot.api.cancelEpicInstall(browseRoot.epicAppName)
        else
            browseRoot.api.cancelSteamInstall(browseRoot.steamAppId)
    }

    readonly property bool isPaused:
        !!browseRoot.installStatus && browseRoot.installStatus.state === "paused"

    function togglePause() {
        if (!browseRoot.canCancel)
            return
        if (browseRoot.isEpic) {
            if (browseRoot.isPaused)
                browseRoot.api.resumeEpicInstall(browseRoot.epicAppName)
            else
                browseRoot.api.pauseEpicInstall(browseRoot.epicAppName)
        } else if (browseRoot.isPaused)
            browseRoot.api.resumeSteamInstall(browseRoot.steamAppId)
        else
            browseRoot.api.pauseSteamInstall(browseRoot.steamAppId)
    }

    // Hearts and the played ledger are keyed on the library's spelling when
    // the game is owned; IGDB's own name otherwise.
    readonly property string actionName: browseRoot.fromRecommendation
        ? browseRoot.gameName
        : (browseRoot.details.ownedName || browseRoot.details.name || "")

    readonly property int steamAppId:
        browseRoot.gameRow && browseRoot.gameRow.steamAppId > 0 ? browseRoot.gameRow.steamAppId
        : (browseRoot.details.steamAppId > 0 ? browseRoot.details.steamAppId : 0)

    // Only reached with an app id: Check on Steam is hidden for a game without
    // one, which is taken as not on Steam.
    readonly property string steamUrl:
        "https://store.steampowered.com/app/" + browseRoot.steamAppId + "/"

    // isFavorite(), isWishlisted() and playedState() are plain methods, so
    // these counters are what make the buttons re-read them.
    property int favoriteRevision: 0
    property int wishlistRevision: 0
    property int playedRevision: 0
    property int finishedRevision: 0

    readonly property bool isFavorite:
        browseRoot.favoriteRevision >= 0 && !!browseRoot.api && browseRoot.actionName !== ""
        && browseRoot.api.isFavorite(browseRoot.actionName)
    readonly property bool isWishlisted:
        browseRoot.wishlistRevision >= 0 && !!browseRoot.api && browseRoot.actionName !== ""
        && browseRoot.api.isWishlisted(browseRoot.actionName)
    readonly property bool isFinished:
        browseRoot.finishedRevision >= 0 && !!browseRoot.api && browseRoot.actionName !== ""
        && browseRoot.api.isFinished(browseRoot.actionName)
    readonly property string playedState:
        (browseRoot.playedRevision >= 0 && !!browseRoot.api && browseRoot.actionName !== "")
            ? browseRoot.api.playedState(browseRoot.actionName) : "none"

    Connections {
        target: browseRoot.api
        function onFavoritesChanged()   { browseRoot.favoriteRevision++; browseRoot.refreshGameRow() }
        function onWishlistChanged()    { browseRoot.wishlistRevision++; browseRoot.refreshGameRow() }
        function onPlayedGamesChanged() { browseRoot.playedRevision++; browseRoot.refreshGameRow() }
        function onFinishedChanged()    { browseRoot.finishedRevision++ }
        function onGameListChanged()    { browseRoot.refreshGameRow() }
        function onRecommendationListChanged() { browseRoot.refreshGameRow() }
        function onOwnedSteamGamesChanged() { browseRoot.refreshGameRow() }
        function onOwnedEpicGamesChanged() { browseRoot.refreshGameRow() }
    }

    function findIn(list) {
        if (!list) return null
        for (let i = 0; i < list.length; i++) {
            if (list[i].name === browseRoot.gameName) return list[i]
        }
        return null
    }

    // The library row for the card that was opened: the title alone finds the
    // first copy of a game installed in two folders. See GameDetails.findOwned().
    function findOwned() {
        const dir = browseRoot.gameDir
        // Asked for by folder first: reading gameList copies the whole library.
        const row = dir !== "" ? browseRoot.api.gameDetailsForInstallDir(dir) : null
        if (row && row.name === browseRoot.gameName) return row
        const list = browseRoot.api.gameList
        for (let i = 0; dir !== "" && i < list.length; i++) {
            if (list[i].installDir === dir && list[i].name === browseRoot.gameName) return list[i]
        }
        return browseRoot.findIn(list)
    }

    // The library first, so an owned game always opens as the owned copy;
    // then every list an unowned pick can be found in.
    function findGameRow() {
        if (!browseRoot.api || browseRoot.gameName === "") return null
        // Owned rows first, installed then not. A game installed once and
        // since removed (or whose install was cancelled) is still in the
        // played, favourite or recommendation lists, and those rows carry no
        // notInstalled flag -- found there first, the page took it for an
        // unowned pick and offered CHECK ON STEAM instead of INSTALL.
        return browseRoot.findOwned()
            || browseRoot.findIn(browseRoot.api.ownedSteamGames)
            || browseRoot.findIn(browseRoot.api.ownedEpicGames)
            || browseRoot.findIn(browseRoot.api.recommendationList)
            || browseRoot.findIn(browseRoot.api.wishlistGames)
            || browseRoot.findIn(browseRoot.api.favoriteGames)
            || browseRoot.findIn(browseRoot.api.playedGames)
    }

    // A refresh must never blank the page under the user: un-hearting an
    // unowned favourite drops it out of the only list that held it, but it is
    // still the game on screen. Same rule as GameDetails.refreshGameData().
    function refreshGameRow() {
        if (!browseRoot.fromRecommendation) return
        const found = browseRoot.findGameRow()
        // Never over to the other copy; see GameDetails.refreshGameData().
        const otherCopy = !!found && !!browseRoot.gameRow && browseRoot.gameDir !== ""
                          && !!found.installDir && found.installDir !== browseRoot.gameDir
        if (found && !otherCopy) browseRoot.gameRow = found
    }

    // ── Controller ──────────────────────────────────────────────────────────
    // The action row as the pad walks it. Browse keeps its three, led by
    // Check on Steam; a recommendation leads with Play or Check on Steam and
    // ends on Uninstall when owned, Wishlist when not. Check on Steam only for
    // a game with a Steam app id -- IGDB's link, or the one the bridge's store
    // search finds when IGDB has none: without one it is taken as not on Steam.
    // Mark as AI slop lives in the cards' ⋮ menu (TileMenu.qml).
    readonly property var actions: !browseRoot.fromRecommendation
        ? (browseRoot.steamAppId > 0 ? ["steam", "played", "favorite", "finished", "wishlist"]
                                     : ["played", "favorite", "finished", "wishlist"])
        : browseRoot.isOwned ? ["play", "played", "favorite", "finished", "uninstall"]
        : browseRoot.notInstalled ? (browseRoot.canCancel ? ["install", "pause", "cancel", "played", "favorite", "finished"]
                                                          : ["install", "played", "favorite", "finished"])
        : browseRoot.steamAppId > 0 ? ["steam", "played", "favorite", "finished", "wishlist"]
                                    : ["played", "favorite", "finished", "wishlist"]
    property int focusedAction: -1
    readonly property string focusedKey:
        browseRoot.focusedAction >= 0 && browseRoot.focusedAction < browseRoot.actions.length
            ? browseRoot.actions[browseRoot.focusedAction] : ""
    // The row can change under the pad -- Check on Steam turns up once an app
    // id arrives, the download buttons come and go -- so focus follows the
    // button it was on rather than staying on its index.
    property string heldKey: ""
    onFocusedActionChanged: browseRoot.heldKey = browseRoot.focusedKey
    onActionsChanged: {
        const i = browseRoot.actions.indexOf(browseRoot.heldKey)
        if (browseRoot.heldKey !== "" && i >= 0)
            browseRoot.focusedAction = i
    }

    // Screenshots, trailers and which of them is open full size; shared with
    // GameDetails.qml. Holds the lightboxes' arrow and Space shortcuts.
    DetailsMedia {
        id: pageMedia
        api: browseRoot.api
        details: browseRoot.details
        active: browseRoot.visible
    }

    // The pad's walk down the page: the action row, then each section below
    // it. See DetailsPadFocus.qml.
    ClassicDetailsPadFocus {
        id: pageFocus
        view: body
        wheel: bodyWheel
        media: pageMedia
        about: aboutSection
        facts: factsSection
        trailers: trailerStrip
        screenshots: screenshotStrip
        reviews: reviewsSection
    }
    // The action row only shows its selection while the pad is on it.
    readonly property bool actionsFocused: pageFocus.zone === "actions"

    // What main.qml's controller hint bar reads to say what A does here.
    readonly property string padZone: pageFocus.zone
    readonly property bool trailerOpen: pageMedia.trailerIndex >= 0
    readonly property bool lightboxOpen: pageMedia.lightboxIndex >= 0
    readonly property bool trailerFullscreen: pageMedia.trailerFullscreen
    readonly property string aboutStep: aboutSection.nextStep
    readonly property bool hasFolder: false

    // Right stick: scroll the page, wherever the selection is.
    function scrollStep(direction) {
        if (pageMedia.anyOpen)
            return
        pageFocus.scrollStep(direction)
    }

    // ── Uninstall confirm step ──────────────────────────────────────────────
    // Steam games hand off to Steam, which prompts on its own. A local or an
    // emulated game is deleted off the disk by us, with nothing to undo it, so
    // those get a confirm row first. armedChoice starts on CANCEL so a stray pad press
    // deletes nothing.
    readonly property int armedDelete: 0
    readonly property int armedCancel: 1
    property bool uninstallArmed: false
    // What the confirm asks, naming the files that go.
    property string uninstallQuestion: ""
    property int armedChoice: -1

    // The About and Details panels' sheen plays once per visit to the page.
    // On aboutToShow rather than in each open function, so reopening the
    // page by any route rearms it, and switching games while it stays open
    // does not.
    onAboutToShow: {
        aboutSection.rearmSheen()
        factsSection.rearmSheen()
    }

    function openFor(item) {
        if (!item || !browseRoot.api) return
        browseRoot.fromRecommendation = false
        browseRoot.gameName = ""
        browseRoot.gameRow = null
        browseRoot.cancelUninstall()
        pageMedia.closeAll()
        pageFocus.reset()
        aboutSection.fold()
        browseRoot.api.loadBrowseDetails(item.igdbId)
        browseRoot.open()
        body.contentY = 0
    }

    // A Recommendations card: by name, since the pick has no IGDB id of its own.
    // installDir is the card's own folder, left out where the list has none.
    function openForGame(name, origin, installDir) {
        if (!name || !browseRoot.api) return
        browseRoot.cancelUninstall()
        pageMedia.closeAll()
        pageFocus.reset()
        aboutSection.fold()
        browseRoot.fromRecommendation = true
        browseRoot.launchOrigin = origin || "Recommendations"
        browseRoot.gameDir = installDir || ""
        browseRoot.gameName = name
        browseRoot.gameRow = browseRoot.findGameRow()
        browseRoot.api.loadBrowseDetailsForGame(name)
        const row = browseRoot.gameRow
        if (row) {
            browseRoot.api.logGameClick(row.name, row.genres, row.tags)
            // Unowned picks fetch their hero and logo, and a name-only row its
            // developer and genres, only when a page asks -- this is that page.
            if (!browseRoot.isOwned) {
                browseRoot.api.ensureArtwork(row.name)
                browseRoot.api.ensureMetadata(row.name)
            }
        }
        browseRoot.open()
        body.contentY = 0
    }

    // Where this game's launch is, from the bridge; drives the Play button.
    readonly property bool gameLaunching:
        !!browseRoot.api && browseRoot.gameName !== "" && browseRoot.api.launchingGames.indexOf(browseRoot.gameName) >= 0
    readonly property bool gameRunning:
        !!browseRoot.api && browseRoot.gameName !== "" && browseRoot.api.runningGames.indexOf(browseRoot.gameName) >= 0
    readonly property bool gameQuitting:
        !!browseRoot.api && browseRoot.gameName !== "" && browseRoot.api.quittingGames.indexOf(browseRoot.gameName) >= 0

    // Play does nothing while a launch is under way, and quits once it is up.
    function play() {
        if (browseRoot.gameName === "" || !browseRoot.api) return
        if (browseRoot.gameRunning)
            browseRoot.api.quitGame(browseRoot.gameName)
        else if (!browseRoot.gameLaunching)
            browseRoot.api.launchGameFrom(browseRoot.gameName, browseRoot.launchOrigin,
                                          (browseRoot.gameRow && browseRoot.gameRow.installDir) || "")
    }
    function openSteam() {
        Qt.openUrlExternally(browseRoot.steamUrl)
    }
    function install() {
        if (browseRoot.notInstalled && browseRoot.isEpic && !browseRoot.installStatus) {
            browseRoot.api.logEpic("EpicInstall", "INSTALL pressed on the details page for "
                                   + browseRoot.gameName)
            browseRoot.epicInstallRequested(browseRoot.epicAppName, browseRoot.gameName,
                                            browseRoot.gameRow.coverPath || "",
                                            browseRoot.gameRow.epicThirdParty || "")
            return
        }
        if (browseRoot.notInstalled && browseRoot.steamAppId > 0 && !browseRoot.installStatus)
            browseRoot.installRequested(browseRoot.steamAppId, browseRoot.gameName,
                                        browseRoot.gameRow ? (browseRoot.gameRow.coverPath || "") : "")
    }
    function toggleFinished() {
        if (browseRoot.actionName === "") return
        browseRoot.api.toggleFinished(browseRoot.actionName)
    }

    function togglePlayed() {
        if (browseRoot.actionName === "" || browseRoot.playedState === "tracked") return
        playedButton.justAdded = browseRoot.playedState === "none"
        browseRoot.api.togglePlayed(browseRoot.actionName)
    }
    function toggleFavorite() {
        if (browseRoot.actionName === "") return
        browseRoot.api.updatePreference(browseRoot.actionName, 1.0)
    }
    // Click and pad both come through here, so adding plays the heart-box
    // drop either way -- and only then, never when the page opens on a game
    // that is already saved. Removing just shows the box open again.
    function toggleWishlist() {
        if (browseRoot.actionName === "" || browseRoot.isOwned) return
        const adding = !browseRoot.isWishlisted
        browseRoot.api.toggleWishlist(browseRoot.actionName)
        if (adding)
            wishlistAction.playHeartBox()
    }

    function requestUninstall() {
        if (!browseRoot.gameRow || !browseRoot.api) return
        const dir = browseRoot.gameRow.installDir || ""
        if (!browseRoot.deletesFiles) {
            browseRoot.api.uninstallGame(browseRoot.gameRow.name, dir)
            browseRoot.close()
            return
        }
        // "" when it cannot go: the bridge has said why (uninstallBlocked).
        browseRoot.uninstallQuestion = browseRoot.api.uninstallQuestion(browseRoot.gameRow.name, dir)
        if (browseRoot.uninstallQuestion === "") return
        browseRoot.armedChoice = browseRoot.focusedAction >= 0 ? browseRoot.armedCancel : -1
        browseRoot.uninstallArmed = true
    }
    function confirmUninstall() {
        if (!browseRoot.gameRow || !browseRoot.api) return
        const name = browseRoot.gameRow.name
        const dir = browseRoot.gameRow.installDir || ""
        browseRoot.cancelUninstall()
        browseRoot.api.uninstallGame(name, dir)
        browseRoot.close()
    }
    function cancelUninstall() {
        browseRoot.uninstallArmed = false
        browseRoot.armedChoice = -1
    }

    function scrollBy(delta) {
        bodyWheel.stop()
        const limit = Math.max(0, body.contentHeight - body.height)
        body.contentY = Math.max(0, Math.min(limit, body.contentY + delta))
    }

    function navigate(direction) {
        if (browseRoot.uninstallArmed) {
            // Armed, the pad only picks between DELETE and CANCEL.
            if (direction !== "left" && direction !== "right") return
            browseRoot.armedChoice = browseRoot.armedChoice === browseRoot.armedCancel
                                     ? browseRoot.armedDelete : browseRoot.armedCancel
            return
        }
        if (pageMedia.navigate(direction))
            return
        // The sections below the action row: About, Details, the trailer and
        // screenshot rows and the reviews.
        if (pageFocus.navigate(direction))
            return
        if (direction === "up" || direction === "down") {
            browseRoot.scrollBy(direction === "down" ? 240 : -240)
            return
        }
        if (browseRoot.focusedAction < 0) {
            browseRoot.focusedAction = 0
            return
        }
        const count = browseRoot.actions.length
        const step = direction === "right" ? 1 : -1
        browseRoot.focusedAction = (browseRoot.focusedAction + step + count) % count
    }

    function activateFocusedAction() {
        if (browseRoot.uninstallArmed) {
            if (browseRoot.armedChoice === browseRoot.armedDelete) browseRoot.confirmUninstall()
            else if (browseRoot.armedChoice === browseRoot.armedCancel) browseRoot.cancelUninstall()
            else browseRoot.armedChoice = browseRoot.armedCancel
            return
        }
        if (pageMedia.activate())
            return
        if (pageFocus.accept())
            return
        switch (browseRoot.focusedKey) {
        case "play":      browseRoot.play(); break
        case "steam":     browseRoot.openSteam(); break
        case "install":   browseRoot.install(); break
        case "pause":     browseRoot.togglePause(); break
        case "cancel":    browseRoot.cancelInstall(); break
        case "played":    browseRoot.togglePlayed(); break
        case "favorite":  browseRoot.toggleFavorite(); break
        case "finished":  browseRoot.toggleFinished(); break
        case "wishlist":  browseRoot.toggleWishlist(); break
        case "uninstall": browseRoot.requestUninstall(); break
        default: browseRoot.focusedAction = 0
        }
    }

    // One level back: the uninstall confirm, then a lightbox, then the page.
    // True means handled.
    function handleBack() {
        if (browseRoot.uninstallArmed) {
            browseRoot.cancelUninstall()
            return true
        }
        return pageMedia.handleBack()
    }

    // True once the page's own title has scrolled up under the sticky header,
    // which then carries it. One line both ways, so scrolling back up to the
    // title hands it back the moment any of it would show again.
    property bool titleDocked: false

    function updateTitleDock() {
        const bottom = titleText.mapToItem(page, 0, titleText.height).y
        browseRoot.titleDocked = bottom - body.contentY < stickyHeader.height
    }

    onFromRecommendationChanged: browseRoot.updateTitleDock()

    onClosed: {
        browseRoot.focusedAction = -1
        pageMedia.closeAll()
        browseRoot.cancelUninstall()
    }

    // Esc goes one level back rather than straight out, so it is handled here
    // instead of through closePolicy.
    Shortcut {
        sequence: "Esc"
        enabled: browseRoot.visible
        onActivated: if (!browseRoot.handleBack()) browseRoot.close()
    }
    // Left, Right and Space for the lightboxes live in DetailsMedia.

    // A trailer gone full screen takes the whole window; see DetailsMedia.qml.
    width: pageMedia.trailerFullscreen ? parent.width : parent.width * 0.9
    height: pageMedia.trailerFullscreen ? parent.height : parent.height * 0.9
    x: (parent.width - width) / 2; y: (parent.height - height) / 2
    modal: true; focus: true
    // Shaded by the launcher instead; see GameDetails.qml.
    dim: false
    padding: 0
    closePolicy: Popup.CloseOnPressOutside

    background: Rectangle {
        color: ClassicTheme.bgPanel
        radius: pageMedia.trailerFullscreen ? 0 : 20
        border.color: ClassicTheme.borderQuiet
        border.width: pageMedia.trailerFullscreen ? 0 : 1
    }

    // The same entrance as GameDetails.qml, which explains it.
    property int enterDelay: 0

    enter: Transition {
        SequentialAnimation {
            PropertyAction { property: "opacity"; value: 0.0 }
            PropertyAction { property: "scale"; value: 1.06 }
            PauseAnimation { duration: browseRoot.enterDelay }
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
    component ActionButton: ClassicActionButton {
        mouseInControl: browseRoot.mouseInControl
    }

    // The pad's selection in the action row, and on the delete confirm.
    function padOn(key) {
        return browseRoot.padInControl && browseRoot.actionsFocused && browseRoot.focusedKey === key
    }
    function padOnChoice(choice) {
        return browseRoot.padInControl && browseRoot.armedChoice === choice
    }

    contentItem: Item {
        clip: true

        // Holds the page. Once the bar has settled over it, its top strip is not
        // drawn: the banner is square there and showed outside the bar's corners.
        Item {
            id: bodyClip
            width: parent.width
            y: stickyHeader.settled ? stickyHeader.cornerRadius : 0
            height: parent.height - y
            clip: true
        }
        Flickable {
            id: body
            parent: bodyClip
            y: -bodyClip.y
            // Sized from the window, not from bodyClip: a height that changed for
            // even a moment as the bar settled would pull the page back up.
            width: bodyClip.parent.width
            height: bodyClip.parent.height
            contentWidth: width
            contentHeight: page.height
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: VortexScrollBar { }
            WheelScroller { id: bodyWheel; view: body }

            onContentYChanged: browseRoot.updateTitleDock()

            Column {
                id: page
                width: body.width
                spacing: 0

                // Details landing while scrolled can move the title.
                onHeightChanged: browseRoot.updateTitleDock()

                // ── Hero ────────────────────────────────────────────────────
                // The Library page's Steam-style header (FrostedHero.qml), for
                // a Browse result and a recommendation alike; what is declared
                // inside goes into its frosted band.
                //
                // A recommendation reads its own row's art first, as
                // GameDetails does. A Browse result takes the bridge's
                // bannerUrl and logoUrl -- SteamGridDB, else Steam's CDN for a
                // Steam game -- and IGDB's own banner only once that lookup
                // has finished without one; the cover holds the page meanwhile
                // -- SteamGridDB's grid, or IGDB's once SteamGridDB has none.
                //
                // A not-installed Steam game is the exception. Its row's art is
                // Steam's CDN, so it takes the bridge's lookup like a Browse
                // result -- SteamGridDB, then Steam -- with its row's own Steam
                // art only where SteamGridDB answered with none. Until it has
                // answered the hero is left empty, cover and all, so Steam's
                // art is never shown only to be replaced. Art under Images/
                // from an earlier install is SteamGridDB's already and stays
                // first.
                FrostedHero {
                    id: heroBanner
                    readonly property var row: browseRoot.fromRecommendation ? browseRoot.gameRow : null
                    readonly property bool lookupFirst: browseRoot.notInstalled
                    readonly property bool lookupWaiting:
                        heroBanner.lookupFirst && browseRoot.details.artPending === true

                    function rowArt(path) {
                        if (!path) return ""
                        if (!heroBanner.lookupFirst || String(path).startsWith("file:")) return path
                        return ""
                    }
                    function steamArt(path) {
                        return (heroBanner.lookupFirst && !heroBanner.lookupWaiting && path) ? path : ""
                    }
                    // SteamGridDB's grid, else IGDB's cover -- but IGDB's only
                    // once the bridge knows SteamGridDB has none (coverSettled),
                    // so it is never shown and then swapped out.
                    readonly property string liveCover: browseRoot.details.liveCoverUrl
                        || (browseRoot.details.coverSettled === true ? browseRoot.details.coverUrl : "")
                        || ""

                    width: parent.width
                    // Taller when a narrow window wraps the action row, so the
                    // logo above it keeps its room.
                    height: Math.max(460, Math.round(body.height * 0.6), 170 + bandNeeds)
                    readonly property real bandNeeds:
                        titleText.height + 14 + (genreLine.visible ? genreLine.height + 14 : 0)
                        + (browseRoot.uninstallArmed ? uninstallConfirm.height : actionBar.height)
                        + (sharedLine.visible ? sharedLine.height + 14 : 0) + 28
                    heroSource: heroBanner.rowArt(heroBanner.row && heroBanner.row.heroPath)
                                || browseRoot.details.bannerUrl
                                || heroBanner.steamArt(heroBanner.row && heroBanner.row.heroPath)
                                || (browseRoot.details.artPending ? "" : browseRoot.details.heroUrl)
                                || (heroBanner.lookupWaiting ? "" : heroBanner.liveCover)
                                || ""
                    logoSource: heroBanner.rowArt(heroBanner.row && heroBanner.row.logoPath)
                                || browseRoot.details.logoUrl
                                || heroBanner.steamArt(heroBanner.row && heroBanner.row.logoPath)
                                || ""
                    coverSource: heroBanner.lookupWaiting ? ""
                                 : (heroBanner.row && heroBanner.row.coverPath)
                                   || heroBanner.liveCover
                    artName: browseRoot.details.liveArtName || browseRoot.details.name || ""

                    Text {
                        id: titleText
                        width: parent.width
                        // The card's spelling for a recommendation, so the page
                        // is titled as the card that opened it.
                        text: browseRoot.fromRecommendation
                              ? browseRoot.gameName : (browseRoot.details.name || "")
                        color: ClassicTheme.textPrimary
                        font.pixelSize: 32; font.bold: true
                        height: 44
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                    }

                    // Genres: close under the title they describe, and clear of
                    // the buttons. Their line is held while IGDB is asked, so the
                    // title does not jump when they land.
                    Item {
                        id: genreLine
                        readonly property bool inLibrary: browseRoot.isOwned && !browseRoot.fromRecommendation
                        width: parent.width
                        height: Math.max(32, genreFlow.implicitHeight) + 4
                        visible: browseRoot.loading || genreLine.inLibrary || genreRepeater.count > 0
                        Flow {
                            id: genreFlow
                            y: -6
                            width: parent.width
                            spacing: 8

                            GlassChip {
                                visible: genreLine.inLibrary
                                label: "In library"
                                tint: ClassicTheme.overlayPositive
                            }

                            Repeater {
                                id: genreRepeater
                                // IGDB's list; until it answers, or when it has
                                // none, the row's own, which is pre-joined.
                                model: {
                                    const split = function (list) {
                                        if (!list || list === "Unknown" || list === "N/A") return []
                                        return (typeof list === "string" ? list.split(",") : Array.from(list))
                                            .map(function (part) { return String(part).trim() })
                                            .filter(function (part) { return part !== "" })
                                    }
                                    const found = browseRoot.fromRecommendation && browseRoot.loading
                                                  ? [] : split(browseRoot.details.genres)
                                    return found.length > 0 ? found
                                         : split(browseRoot.fromRecommendation && browseRoot.gameRow
                                                 ? browseRoot.gameRow.genres : "")
                                }
                                delegate: GlassChip {
                                    required property string modelData
                                    label: modelData
                                }
                            }
                        }
                    }

                    // The ways to keep a game, led by Play, Install or Check on Steam,
                    // and for an owned one its two numbers. The last stop on the
                    // pad's run sits at the far right: Uninstall for an owned
                    // recommendation, Wishlist otherwise.
                    ClassicActionRow {
                        id: actionBar
                        width: parent.width
                        visible: !browseRoot.uninstallArmed

                        ClassicPlayButton {
                            visible: browseRoot.actions.indexOf("play") >= 0
                            launching: browseRoot.gameLaunching
                            running: browseRoot.gameRunning
                            quitting: browseRoot.gameQuitting
                            mouseInControl: browseRoot.mouseInControl
                            focused: browseRoot.padOn("play")
                            onTriggered: browseRoot.play()
                        }

                        // Owned, not installed: the launcher's drive picker, then
                        // the download's progress in place.
                        ActionButton {
                            id: installButton
                            visible: browseRoot.actions.indexOf("install") >= 0
                            iconSource: browseRoot.isEpic ? "assets/epic.png" : "assets/steam.png"
                            iconSize: 28
                            // The number changes as it downloads; the button does not.
                            reserve: browseRoot.canCancel ? "Installing 100%" : ""
                            label: {
                                const s = browseRoot.installStatus
                                if (!s) return "Install"
                                if (s.state === "done") return "Installed"
                                if (s.state === "paused") return "Paused " + s.percent + "%"
                                if (s.state === "downloading") return "Installing " + s.percent + "%"
                                return "Starting…"
                            }
                            restColor: browseRoot.isEpic ? ClassicTheme.epicBg : ClassicTheme.steamBg
                            hoverColor: browseRoot.isEpic ? ClassicTheme.epicBgPressed : ClassicTheme.steamBgHover
                            // Heavier for as long as the download is under way,
                            // paused included.
                            lineColor: browseRoot.isEpic ? ClassicTheme.epicAccent : ClassicTheme.steamAccent
                            lineWidth: browseRoot.canCancel ? 2 : 1
                            // The same sweep as the game's card while it
                            // downloads; still while paused.
                            sweeping: browseRoot.canCancel && !browseRoot.isPaused
                                      && !(browseRoot.api && browseRoot.api.reduceMotion)
                            focused: browseRoot.padOn("install")
                            onTriggered: browseRoot.install()
                        }

                        // Pauses the download, then resumes it.
                        ActionButton {
                            visible: browseRoot.notInstalled && browseRoot.canCancel
                            sidePadding: 16
                            iconSize: 20
                            lineIcon: browseRoot.isPaused ? "" : "pause"
                            iconSource: browseRoot.isPaused ? "assets/play_hover.png" : ""
                            tip: browseRoot.isPaused ? "Resume the download" : "Pause the download"
                            focused: browseRoot.padOn("pause")
                            onTriggered: browseRoot.togglePause()
                        }

                        ActionButton {
                            visible: browseRoot.notInstalled && browseRoot.canCancel
                            sidePadding: 16
                            iconSize: 20
                            iconSource: "assets/close.png"
                            tip: "Cancel the download"
                            focused: browseRoot.padOn("cancel")
                            onTriggered: browseRoot.cancelInstall()
                        }

                        ActionButton {
                            visible: browseRoot.actions.indexOf("steam") >= 0
                            // Relative so it survives the module's
                            // RESOURCE_PREFIX, as GameDetails does.
                            iconSource: "assets/steam.png"
                            iconSize: 28
                            label: "Check on Steam"
                            restColor: ClassicTheme.steamBg
                            hoverColor: ClassicTheme.steamBgHover
                            lineColor: ClassicTheme.steamAccent
                            lineWidth: 1
                            focused: browseRoot.padOn("steam")
                            onTriggered: browseRoot.openSteam()
                        }

                        // Pointing at a mark made by hand offers to take it back,
                        // but not on the very press that made it.
                        ActionButton {
                            id: playedButton
                            readonly property bool tracked: browseRoot.playedState === "tracked"
                            readonly property bool manual: browseRoot.playedState === "manual"
                            readonly property bool offersRemoval:
                                playedButton.manual && playedButton.emphasized && !playedButton.justAdded
                            property bool justAdded: false
                            onEmphasizedChanged: if (!playedButton.emphasized) playedButton.justAdded = false

                            lineIcon: playedButton.offersRemoval ? "close"
                                    : playedButton.active ? "check" : "plus"
                            iconSize: 18
                            label: playedButton.offersRemoval ? "Remove from played"
                                 : playedButton.active ? "Played" : "Add to played"
                            centred: true
                            reserve: "Remove from played"
                            active: playedButton.tracked || playedButton.manual
                            restColor: playedButton.active ? ClassicTheme.positiveDim : ClassicTheme.button
                            hoverColor: playedButton.active ? ClassicTheme.positiveDimHover : ClassicTheme.buttonHover
                            // Recorded playtime is history; only a mark
                            // made by hand can be taken back.
                            available: !playedButton.tracked && browseRoot.actionName !== ""
                            focused: browseRoot.padOn("played")
                            tip: playedButton.tracked ? "Vortex has recorded playtime for this game" : ""
                            onTriggered: browseRoot.togglePlayed()
                        }

                        ActionButton {
                            heart: true
                            label: browseRoot.isFavorite ? "Favorited" : "Favorite"
                            reserve: "Favorited"
                            active: browseRoot.isFavorite
                            available: browseRoot.actionName !== ""
                            focused: browseRoot.padOn("favorite")
                            onTriggered: browseRoot.toggleFavorite()
                        }

                        // Played through. Marking an unplayed game also
                        // marks it played, for the Played tab's filter.
                        FinishedToggle {
                            visible: browseRoot.actionName !== ""
                            checked: browseRoot.isFinished
                            mouseInControl: browseRoot.mouseInControl
                            focused: browseRoot.padOn("finished")
                            onToggled: browseRoot.toggleFinished()
                        }

                        ClassicStats {
                            visible: yourGame.wanted
                            // An owned recommendation's playtime and last played, read
                            // off its library row. Time actually played -- the session
                            // total with idle taken out -- except for a Steam game
                            // showing Steam's own figure; Idle time in Your game says
                            // which.
                            ClassicStat {
                                label: "Play time"
                                value: browseRoot.gameRow && browseRoot.gameRow.playtime ? browseRoot.gameRow.playtime : "0m"
                            }
                            ClassicStat {
                                label: "Last played"
                                // Hours brought over from elsewhere come without a date.
                                value: {
                                    const row = browseRoot.gameRow
                                    if (!row) return "Never"
                                    if (row.lastPlayed && row.lastPlayed !== "Never" && row.lastPlayed !== "N/A")
                                        return row.lastPlayed
                                    return row.playtimeSeconds > 0 ? "Not recorded" : "Never"
                                }
                            }
                        }

                        trailing: [
                            ActionButton {
                                id: wishlistAction
                                visible: browseRoot.actions.indexOf("wishlist") >= 0
                                heartBox: true
                                minimumWidth: 204
                                centred: true
                                reserve: "Add to wishlist"
                                label: browseRoot.isOwned ? "Owned"
                                     : browseRoot.isWishlisted ? "Wishlisted" : "Add to wishlist"
                                active: browseRoot.isWishlisted
                                restColor: browseRoot.isWishlisted ? ClassicTheme.positiveDim : ClassicTheme.button
                                hoverColor: browseRoot.isWishlisted ? ClassicTheme.positiveDimHover : ClassicTheme.buttonHover
                                // A game you own is not one you want to buy.
                                available: !browseRoot.isOwned && browseRoot.actionName !== ""
                                focused: browseRoot.padOn("wishlist")
                                onTriggered: browseRoot.toggleWishlist()
                            },

                            // Owned recommendations only. Steam games hand off to
                            // Steam; a local one arms the confirm.
                            ActionButton {
                                visible: browseRoot.actions.indexOf("uninstall") >= 0
                                // The lid lifts on hover or pad focus. The two PNGs
                                // carry dangerRest and dangerIcon baked in.
                                iconSource: emphasized ? "assets/trash_open.png" : "assets/trash.png"
                                label: "Uninstall"
                                sidePadding: 14
                                restColor: Qt.alpha(ClassicTheme.dangerBg, 0)
                                hoverColor: ClassicTheme.dangerBg
                                focused: browseRoot.padOn("uninstall")
                                onTriggered: browseRoot.requestUninstall()
                            }
                        ]
                    }

                    // Confirm step -- a local or emulated uninstall deletes the game's
                    // files off the disk, so it is never one click. Steam games skip this.
                    Row {
                        id: uninstallConfirm
                        width: parent.width
                        spacing: 12
                        visible: browseRoot.uninstallArmed

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.min(implicitWidth, uninstallConfirm.width
                                            - deleteButton.width - keepButton.width - 24)
                            wrapMode: Text.Wrap
                            text: browseRoot.uninstallQuestion
                            color: ClassicTheme.textPrimary
                            font.pixelSize: 18; font.weight: Font.DemiBold
                        }

                        ActionButton {
                            id: deleteButton
                            label: "Delete"
                            restColor: ClassicTheme.dangerRest
                            hoverColor: ClassicTheme.dangerRestHover
                            focused: browseRoot.padOnChoice(browseRoot.armedDelete)
                            onTriggered: browseRoot.confirmUninstall()
                        }

                        ActionButton {
                            id: keepButton
                            label: "Cancel"
                            focused: browseRoot.padOnChoice(browseRoot.armedCancel)
                            onTriggered: browseRoot.cancelUninstall()
                        }
                    }

                    // Lent by a Steam Family member: who, under the action that
                    // installs it with their licence.
                    Text {
                        id: sharedLine
                        visible: !!browseRoot.gameRow && browseRoot.gameRow.familyShared === true
                        text: {
                            if (!browseRoot.gameRow || !browseRoot.api) return ""
                            const name = browseRoot.api.familyMembers[browseRoot.gameRow.sharedById || ""]
                            return name ? "Shared by " + name + " through Steam Family"
                                        : "Shared through Steam Family"
                        }
                        color: ClassicTheme.onSilverLink
                        font.pixelSize: 15
                    }
                }

                // ── Body ────────────────────────────────────────────────────
                Column {
                    id: content
                    x: 40
                    width: parent.width - 80
                    topPadding: 24
                    bottomPadding: 40
                    spacing: 32

                    // Not for a recommendation: its own row is still on the
                    // page, so IGDB failing loses detail rather than the game.
                    Text {
                        visible: !browseRoot.loading && !!browseRoot.details.error
                                 && !browseRoot.fromRecommendation
                        text: browseRoot.details.error || ""
                        color: ClassicTheme.dangerText
                        font.pixelSize: 15
                        opacity: browseRoot.revealAt(0)
                    }

                    // What it is and, for an owned recommendation, where it lives:
                    // side by side, or one under the other when the page is narrow.
                    // The first alone takes the whole width.
                    Item {
                        id: panels
                        width: parent.width
                        readonly property bool paired: aboutSection.visible && yourGame.visible
                        readonly property bool abreast: panels.paired && panels.width >= 900
                        readonly property int gap: 24
                        // Your game has a few short facts, About has prose: 40 to 60,
                        // but never too narrow for a folder's path.
                        readonly property real gameWidth: panels.abreast
                            ? Math.max(438, Math.round((panels.width - panels.gap) * 0.4)) : panels.width
                        readonly property real aboutWidth: panels.abreast
                            ? panels.width - panels.gap - panels.gameWidth : panels.width
                        visible: aboutSection.wanted || yourGame.wanted
                        height: panels.abreast
                                ? Math.max(aboutSection.implicitHeight, yourGame.implicitHeight)
                                : (aboutSection.visible ? aboutSection.implicitHeight : 0)
                                  + (panels.paired ? panels.gap : 0)
                                  + (yourGame.visible ? yourGame.implicitHeight : 0)

                        // About. On its own it waits for IGDB under the loading
                        // gamepad; beside Your game it holds its place.
                        ClassicAboutSection {
                            id: aboutSection
                            readonly property bool wanted:
                                browseRoot.loading ? yourGame.wanted : aboutSection.hasContent
                            width: panels.aboutWidth
                            height: panels.abreast ? panels.height : implicitHeight
                            besideHeight: panels.abreast ? yourGame.implicitHeight : 0
                            onFolded: pageFocus.reveal(aboutSection)
                            // The answer to the last game's question until this one's lands.
                            details: browseRoot.loading ? ({}) : browseRoot.details
                            waiting: browseRoot.loading
                            reveal: yourGame.wanted ? browseRoot.revealAt(0) : 1
                            padFocused: pageFocus.zone === "about" && browseRoot.padInControl
                            visible: aboutSection.wanted
                            opacity: yourGame.wanted ? 1 : browseRoot.revealAt(0)
                            transform: Translate { y: yourGame.wanted ? 0 : 16 * (1 - browseRoot.revealAt(0)) }
                        }

                        // Your game -- where an owned recommendation lives, and how
                        // the header's playtime was counted. A plain readout: folder
                        // actions belong to the Library tab.
                        GlossPanel {
                            id: yourGame
                            title: "YOUR GAME"
                            readonly property var row: browseRoot.gameRow
                            readonly property string installDir:
                                yourGame.row && yourGame.row.installDir ? yourGame.row.installDir : ""
                            readonly property bool wanted:
                                browseRoot.fromRecommendation && browseRoot.isOwned && !!yourGame.row

                            x: panels.abreast ? panels.aboutWidth + panels.gap : 0
                            y: panels.abreast || !aboutSection.visible
                               ? 0 : aboutSection.implicitHeight + panels.gap
                            width: panels.gameWidth
                            // As tall as About at rest; About grows on its own.
                            height: panels.abreast ? Math.max(implicitHeight, aboutSection.restingHeight)
                                                   : implicitHeight
                            visible: yourGame.wanted

                            // The install's size, counted by the bridge off the UI
                            // thread; see GameDetails.qml, which does the same.
                            property double sizeBytes: -1
                            property bool sizeCounting: false

                            onInstallDirChanged: {
                                yourGame.sizeBytes = -1
                                yourGame.sizeCounting = false
                                if (!browseRoot.api || yourGame.installDir === "")
                                    return
                                yourGame.sizeBytes = browseRoot.api.requestInstallSize(yourGame.installDir)
                                yourGame.sizeCounting = true
                            }

                            function formatSize(bytes) {
                                const units = ["B", "KB", "MB", "GB", "TB"]
                                let v = bytes, i = 0
                                while (v >= 1024 && i < units.length - 1) { v /= 1024; i++ }
                                return (i === 0 ? String(v) : v.toFixed(v >= 100 ? 0 : 1)) + " " + units[i]
                            }

                            Connections {
                                target: browseRoot.api
                                function onInstallSizeReady(installDir, bytes) {
                                    if (installDir !== yourGame.installDir) return
                                    yourGame.sizeCounting = false
                                    yourGame.sizeBytes = bytes
                                }
                            }

                            Column {
                                width: parent.width
                                // Its first line already stands clear of the title's rule.
                                topPadding: -9

                                ClassicInfoRow {
                                    ruled: false
                                    // An emulated game can be one file rather than a folder.
                                    label: !!yourGame.row && yourGame.row.source !== "Local" && yourGame.row.source !== "Steam"
                                           && yourGame.row.source !== "Epic"
                                           && /\.(?=[a-z0-9]*[a-z])[a-z0-9]{2,5}$/i.test(yourGame.installDir)
                                           ? "File" : "Folder"
                                    value: yourGame.installDir !== "" ? yourGame.installDir : "Unknown path"
                                }
                                ClassicInfoRow {
                                    visible: yourGame.installDir !== ""
                                             && (yourGame.sizeBytes >= 0 || yourGame.sizeCounting)
                                    label: "Size"
                                    value: yourGame.sizeBytes >= 0 ? yourGame.formatSize(yourGame.sizeBytes)
                                                                   : "Calculating…"
                                }
                                // A Steam game showing Steam's own figure arrives with
                                // nothing deducted, so say which kind the header's
                                // number is rather than leave the reader to guess.
                                ClassicInfoRow {
                                    visible: !!yourGame.row && yourGame.row.idleSeconds > 0
                                    label: "Idle time"
                                    value: !yourGame.row ? ""
                                         : yourGame.row.idleDeducted
                                           ? yourGame.row.idleTime + ", taken out of "
                                             + yourGame.row.totalPlaytime + " total"
                                           : yourGame.row.idleTime + ", observed by Vortex"
                                }
                            }
                        }
                    }

                    // One of LoadingGamepad's five colourways, picked afresh each
                    // time a load starts and never the same one twice running.
                    Item {
                        id: loadingIcon
                        readonly property int variantCount: 5
                        property int variant: 1

                        function pickVariant() {
                            const next = 1 + Math.floor(Math.random() * (variantCount - 1))
                            variant = next >= variant ? next + 1 : next
                        }

                        visible: browseRoot.loading
                        onVisibleChanged: if (visible) pickVariant()
                        Component.onCompleted: pickVariant()
                        width: parent.width
                        height: 380

                        LoadingGamepad {
                            anchors.centerIn: parent
                            anchors.verticalCenterOffset: -36
                            width: 360; height: 315
                            variant: loadingIcon.variant
                            running: parent.visible
                        }
                    }

                    // Details
                    ClassicFactsSection {
                        id: factsSection
                        width: parent.width
                        details: browseRoot.details
                        // A recommendation's own row answers wherever IGDB has
                        // nothing, so a game IGDB never resolved still shows
                        // everything GameDetails used to.
                        row: browseRoot.fromRecommendation ? browseRoot.gameRow : null
                        visible: !browseRoot.loading && factsSection.hasContent
                        padFocused: pageFocus.zone === "facts" && browseRoot.padInControl
                        opacity: browseRoot.revealAt(1)
                        transform: Translate { y: 16 * (1 - browseRoot.revealAt(1)) }
                    }

                    // Trailers
                    TrailerStrip {
                        id: trailerStrip
                        width: parent.width
                        focusedIndex: pageFocus.zone === "trailers" ? pageFocus.trailerIndex : -1
                        trailers: pageMedia.trailers
                        mouseInControl: browseRoot.mouseInControl
                        visible: !browseRoot.loading && pageMedia.trailers.length > 0
                        opacity: browseRoot.revealAt(2)
                        transform: Translate { y: 16 * (1 - browseRoot.revealAt(2)) }
                        onPicked: (index) => pageMedia.openTrailer(index)
                    }

                    // Screenshots
                    ScreenshotStrip {
                        id: screenshotStrip
                        width: parent.width
                        focusedIndex: pageFocus.zone === "screenshots" ? pageFocus.shotIndex : -1
                        screenshots: pageMedia.screenshots
                        mouseInControl: browseRoot.mouseInControl
                        visible: !browseRoot.loading && pageMedia.screenshots.length > 0
                        opacity: browseRoot.revealAt(2)
                        transform: Translate { y: 16 * (1 - browseRoot.revealAt(2)) }
                        onPicked: (index) => pageMedia.openScreenshot(index)
                    }

                    // Reviews
                    ClassicReviewsSection {
                        id: reviewsSection
                        width: parent.width
                        api: browseRoot.api
                        mouseInControl: browseRoot.mouseInControl
                        focusedIndex: pageFocus.zone === "reviews" ? pageFocus.reviewIndex : -1
                        details: browseRoot.details
                        reviews: browseRoot.reviews
                        // A recommendation can still have Steam reviews when
                        // IGDB failed: the bridge fetches them off the row's app.
                        visible: !browseRoot.loading
                                 && (!browseRoot.details.error || browseRoot.fromRecommendation)
                        opacity: browseRoot.revealAt(3)
                        transform: Translate { y: 16 * (1 - browseRoot.revealAt(3)) }
                    }
                }
            }
        }

        // ── Sticky title ────────────────────────────────────────────────────
        // Slides in once the page's own title has scrolled away, and stays
        // pinned until it scrolls back. Under CLOSE and the lightbox.
        ClassicDock {
            id: stickyHeader
            width: parent.width
            shown: browseRoot.titleDocked
            source: heroBanner.glassSource
            logoSource: heroBanner.shownLogo
            name: browseRoot.fromRecommendation
                  ? browseRoot.gameName : (browseRoot.details.name || "")
            canPlay: browseRoot.actions.indexOf("play") >= 0
            launching: browseRoot.gameLaunching
            running: browseRoot.gameRunning
            quitting: browseRoot.gameQuitting
            mouseInControl: browseRoot.mouseInControl
            onPlayed: browseRoot.play()
            onWheeled: (wheel) => bodyWheel.take(wheel)
        }

        // CLOSE -- outside the Flickable so it stays put while the page scrolls.
        ClassicCloseButton {
            anchors { top: parent.top; right: parent.right; margins: 20 }
            mouseInControl: browseRoot.mouseInControl
            onTriggered: browseRoot.close()
        }

        // ── Lightboxes ──────────────────────────────────────────────────────
        // Over everything, CLOSE included; see DetailsMedia.qml.
        ScreenshotLightbox {
            radius: 20
            anchors.fill: parent
            media: pageMedia
        }
        TrailerLightbox {
            radius: pageMedia.trailerFullscreen ? 0 : 20
            anchors.fill: parent
            media: pageMedia
            api: browseRoot.api
            pageVisible: browseRoot.visible
        }
    }
}
