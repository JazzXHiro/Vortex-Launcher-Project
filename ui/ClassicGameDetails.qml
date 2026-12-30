pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Effects
import Vortex

Popup {
    id: detailsRoot

    property string selectedGameName: ""
    // The install folder of the card that was opened. One game can be installed
    // in two folders, and both cards then carry the same title.
    property string selectedInstallDir: ""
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
        sectionsShown: detailsRoot.metadataExpanded
        onExpandRequested: detailsRoot.metadataExpanded = true
    }
    // ── Edit mode ────────────────────────────────────────────────────────────
    // ALT + click anywhere on the page brings up the "change image" buttons on
    // the hero and the logo (ArtSwapButton.qml). Not once the page has scrolled
    // the hero away into the sticky header, and scrolling that far leaves it.
    property bool artEditing: false
    readonly property bool canEditArt:
        detailsRoot.isOwned && !!detailsRoot.api && !!detailsRoot.gameData
        && !!detailsRoot.gameData.installDir
    function enterArtEditing() {
        if (detailsRoot.canEditArt && !detailsRoot.titleDocked && !detailsRoot.editingAny)
            detailsRoot.artEditing = true
    }
    onTitleDockedChanged: if (detailsRoot.titleDocked) detailsRoot.artEditing = false

    // Esc leaves edit mode; closePolicy leaves Escape alone until it has.
    Shortcut {
        sequence: "Esc"
        enabled: detailsRoot.visible && detailsRoot.artEditing
                 && !pageMedia.anyOpen && !detailsRoot.editingAny
        onActivated: detailsRoot.artEditing = false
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
    // Owned games get Play / Favourite / Finished / Uninstall; unowned discovery picks get
    // Check on Steam / Favourite / Finished / Wishlist, the first slot skipped for a game
    // that is not on Steam (see hasPlaySlot).
    readonly property bool isOwned:
        !!detailsRoot.gameData && detailsRoot.gameData.matched !== false

    readonly property int actionPlay: 0        // doubles as "Check on Steam" when unowned
    readonly property int actionFavorite: 1
    readonly property int actionFinished: 2
    readonly property int actionUninstall: 3   // doubles as "Add to Wishlist" when unowned
    readonly property int actionCount: 4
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
    // A hidden input would stay the page's focus item, and Escape would never
    // reach the page again.
    onEditingAnyChanged: {
        if (detailsRoot.editingAny) return
        titleEdit.focus = false
        hoursEdit.focus = false
        minutesEdit.focus = false
    }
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
    // Steam games hand off to Steam, which prompts on its own. A local or an
    // emulated game is deleted off the disk by us, with nothing to undo it, so
    // those get a confirm row first. armedChoice follows the same -1 = "mouse only" rule as
    // focusedAction, and starts on CANCEL so a stray pad press deletes nothing.
    readonly property int armedDelete: 0
    readonly property int armedCancel: 1
    property bool uninstallArmed: false
    // What the confirm asks, naming the files that go.
    property string uninstallQuestion: ""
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
    // Any game an emulator plays, whichever console it is for. Uninstalling one
    // deletes its files and keeps its saves (source/rom_uninstall.h).
    readonly property bool isEmulated:
        !!detailsRoot.gameData && !!detailsRoot.gameData.source
        && detailsRoot.gameData.source !== "Steam" && !detailsRoot.isEpicGame
        && !detailsRoot.isLocalGame
    // A Switch ROM.
    readonly property bool isSwitchGame:
        !!detailsRoot.gameData && detailsRoot.gameData.source === "Switch"
    // A 3DS ROM, played through Azahar.
    readonly property bool isN3dsGame:
        !!detailsRoot.gameData && detailsRoot.gameData.source === "3DS"
    // A DS ROM, played through melonDS, DeSmuME or RetroArch.
    readonly property bool isDsGame:
        !!detailsRoot.gameData && detailsRoot.gameData.source === "DS"
    // A PS2 disc image, played through PCSX2 or RetroArch.
    readonly property bool isPs2Game:
        !!detailsRoot.gameData && detailsRoot.gameData.source === "PS2"
    // A PS1 disc image, played through DuckStation or RetroArch.
    readonly property bool isPs1Game:
        !!detailsRoot.gameData && detailsRoot.gameData.source === "PS1"
    // An N64 ROM, played through Gopher64 or RetroArch.
    readonly property bool isN64Game:
        !!detailsRoot.gameData && detailsRoot.gameData.source === "N64"
    // An NES or Famicom Disk System ROM, played through Mesen or RetroArch.
    readonly property bool isNesGame:
        !!detailsRoot.gameData && detailsRoot.gameData.source === "NES"
    // An SNES or Super Famicom ROM, played through Snes9x, bsnes, Mesen or
    // RetroArch.
    readonly property bool isSnesGame:
        !!detailsRoot.gameData && detailsRoot.gameData.source === "SNES"
    // An Atari 2600 ROM, played through Stella or RetroArch.
    readonly property bool isA2600Game:
        !!detailsRoot.gameData && detailsRoot.gameData.source === "Atari 2600"
    // An Atari 5200 ROM, played through Altirra or RetroArch.
    readonly property bool isA5200Game:
        !!detailsRoot.gameData && detailsRoot.gameData.source === "Atari 5200"
    // An Atari 7800 ROM, played through A7800 or RetroArch.
    readonly property bool isA7800Game:
        !!detailsRoot.gameData && detailsRoot.gameData.source === "Atari 7800"
    // An Atari Jaguar cartridge or disc, played through BigPEmu or RetroArch.
    readonly property bool isJaguarGame:
        !!detailsRoot.gameData && detailsRoot.gameData.source === "Atari Jaguar"
    // A Genesis, Sega 32X or Sega CD game, played through BlastEm, ares, Kega
    // Fusion or RetroArch.
    readonly property bool isSegaGame:
        !!detailsRoot.gameData && (detailsRoot.gameData.source === "Genesis"
                                   || detailsRoot.gameData.source === "Sega 32X"
                                   || detailsRoot.gameData.source === "Sega CD")
    // A Saturn game, played through Ymir, YabaSanshiro, Mednafen or RetroArch.
    readonly property bool isSaturnGame:
        !!detailsRoot.gameData && detailsRoot.gameData.source === "Saturn"
    // A Dreamcast game, played through Flycast or RetroArch.
    readonly property bool isDreamcastGame:
        !!detailsRoot.gameData && detailsRoot.gameData.source === "Dreamcast"
    // A Philips CD-i game, played through openCDi or RetroArch.
    readonly property bool isCdiGame:
        !!detailsRoot.gameData && detailsRoot.gameData.source === "CD-i"
    // A Game Boy, Game Boy Color or Game Boy Advance ROM, played through mGBA,
    // SameBoy (not the GBA), Mesen or RetroArch.
    readonly property bool isGameBoyGame:
        !!detailsRoot.gameData && (detailsRoot.gameData.source === "Game Boy"
                                   || detailsRoot.gameData.source === "GBA")
    // A GameCube disc, played through Dolphin or RetroArch.
    readonly property bool isGameCubeGame:
        !!detailsRoot.gameData && detailsRoot.gameData.source === "GameCube"
    // A Wii disc, played through Dolphin.
    readonly property bool isWiiGame:
        !!detailsRoot.gameData && detailsRoot.gameData.source === "Wii"
    // A Wii U game folder, archive or image, played through Cemu.
    readonly property bool isWiiUGame:
        !!detailsRoot.gameData && detailsRoot.gameData.source === "Wii U"
    // An original Xbox disc, played through xemu.
    readonly property bool isXboxGame:
        !!detailsRoot.gameData && detailsRoot.gameData.source === "Xbox"
    // An Xbox 360 game, played through Xenia (Xenia Manager).
    readonly property bool isXbox360Game:
        !!detailsRoot.gameData && detailsRoot.gameData.source === "Xbox 360"
    // A PS3 disc folder, image or installed game, played through RPCS3.
    readonly property bool isPs3Game:
        !!detailsRoot.gameData && detailsRoot.gameData.source === "PS3"
    // A PS4 game's folder, played through shadPS4.
    readonly property bool isPs4Game:
        !!detailsRoot.gameData && detailsRoot.gameData.source === "PS4"
    // A PSP image, .pbp or installed game, played through PPSSPP or RetroArch.
    readonly property bool isPspGame:
        !!detailsRoot.gameData && detailsRoot.gameData.source === "PSP"
    // A game installed in Vita3K, which plays it.
    readonly property bool isVitaGame:
        !!detailsRoot.gameData && detailsRoot.gameData.source === "PS Vita"
    readonly property bool deletesFiles:
        detailsRoot.isLocalGame || detailsRoot.isEmulated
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
            detailsRoot.api.launchGameFrom(detailsRoot.playName, detailsRoot.launchOrigin,
                                           detailsRoot.gameData.installDir || "")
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
        if (!detailsRoot.gameData || !detailsRoot.api)
            return
        if (!detailsRoot.deletesFiles) {
            if (detailsRoot.isEpicGame)
                detailsRoot.api.logEpic("EpicUninstall", "UNINSTALL pressed for "
                                        + detailsRoot.gameData.name + " (Epic launcher install)")
            detailsRoot.api.uninstallGame(detailsRoot.gameData.name,
                                          detailsRoot.gameData.installDir || "")
            detailsRoot.close()
            return
        }
        // "" when it cannot go: the bridge has said why (uninstallBlocked).
        detailsRoot.uninstallQuestion = detailsRoot.api.uninstallQuestion(
            detailsRoot.gameData.name, detailsRoot.gameData.installDir || "")
        if (detailsRoot.uninstallQuestion === "")
            return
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
        detailsRoot.api.uninstallGame(detailsRoot.gameData.name,
                                      detailsRoot.gameData.installDir || "")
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
        case detailsRoot.actionFinished:
            detailsRoot.api.toggleFinished(detailsRoot.gameData.name)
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

    // Opens the page on one card's game: its title and its own folder.
    function showGame(name, installDir) {
        const dir = installDir || ""
        const otherCopy = dir !== detailsRoot.selectedInstallDir
        detailsRoot.selectedInstallDir = dir
        if (name !== detailsRoot.selectedGameName)
            detailsRoot.selectedGameName = name
        else if (otherCopy)
            detailsRoot.gameChosen()
    }

    // The library row of the card that was opened, by title alone only when
    // its folder has no row.
    function findOwned() {
        const list = detailsRoot.api.gameList
        const dir = detailsRoot.selectedInstallDir
        for (let i = 0; dir !== "" && i < list.length; i++) {
            if (list[i].installDir === dir
                && list[i].name === detailsRoot.selectedGameName) return list[i]
        }
        return detailsRoot.findIn(list)
    }

    // True for a row that is the same game installed in another folder.
    function isOtherCopy(row) {
        return detailsRoot.selectedInstallDir !== "" && !!row.installDir
            && row.installDir !== detailsRoot.selectedInstallDir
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
        const owned = detailsRoot.findOwned();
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
        // A rescan lists a folder under a provisional title for a while, and
        // the title then finds only the other copy: keep the page as it is.
        if (found && !(detailsRoot.gameData && detailsRoot.isOtherCopy(found))) {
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
        function onFinishedChanged() { detailsRoot.finishedRevision++; }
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

    // isFinished() is a plain method too; finishedChanged bumps this.
    property int finishedRevision: 0
    readonly property bool isFinished:
        !!detailsRoot.api && !!detailsRoot.gameData
        && detailsRoot.finishedRevision >= 0
        && detailsRoot.api.isFinished(detailsRoot.gameData.name)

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
        detailsRoot.artEditing = false
        pageMedia.closeAll()
        detailsRoot.metadataExpanded = false
    }

    onSelectedGameNameChanged: {
        if (detailsRoot.renaming)
            return;   // same game, new title -- followRename() sets gameData
        detailsRoot.gameChosen();
    }

    function gameChosen() {
        detailsRoot.artEditing = false;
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
                 : pageMedia.anyOpen || detailsRoot.artEditing
                   ? Popup.CloseOnPressOutside
                   : Popup.CloseOnEscape | Popup.CloseOnPressOutside

    background: Rectangle {
        color: ClassicTheme.bgPanel
        radius: pageMedia.trailerFullscreen ? 0 : 20
        border.color: ClassicTheme.borderQuiet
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
        color: ClassicTheme.textMuted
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
        property color activeColor: ClassicTheme.positiveDim
        property color restColor: ClassicTheme.bgActive
        property color hoverColor: ClassicTheme.bgEmphasis
        property color ringColor: ClassicTheme.focusRing
        property color labelColor: ClassicTheme.textPrimary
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
                            color: ClassicTheme.textPrimary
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
                            color: ClassicTheme.textPrimary
                            selectionColor: ClassicTheme.accent
                            selectedTextColor: ClassicTheme.textInverse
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
                                color: ClassicTheme.accent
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
                                restColor: detailsRoot.gameLaunching ? ClassicTheme.positive : ClassicTheme.accent
                                hoverColor: detailsRoot.gameLaunching ? ClassicTheme.positive
                                          : detailsRoot.gameRunning ? ClassicTheme.danger : ClassicTheme.accent
                                ringColor: detailsRoot.gameRunning ? ClassicTheme.focusRing : ClassicTheme.positive
                                labelColor: detailsRoot.gameLaunching || quitHot ? ClassicTheme.textPrimary : ClassicTheme.textInverse
                                focused: detailsRoot.focusedAction === detailsRoot.actionPlay
                                onTriggered: detailsRoot.playOrQuit()
                            }

                            ActionButton {
                                visible: detailsRoot.hasPlaySlot && !detailsRoot.isOwned
                                // Relative so it survives the module's RESOURCE_PREFIX
                                // rather than hardcoding it.
                                iconSource: "assets/steam.png"
                                label: "CHECK ON STEAM"
                                restColor: ClassicTheme.steamBg
                                hoverColor: ClassicTheme.steamBgPressed
                                ringColor: ClassicTheme.steamAccent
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
                                activeColor: ClassicTheme.favorite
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
                                        color: ClassicTheme.textMuted
                                        font.pixelSize: 12; font.bold: true; font.letterSpacing: 1
                                    }
                                    Text {
                                        text: detailsRoot.gameData && detailsRoot.gameData.lastPlayed
                                              ? detailsRoot.gameData.lastPlayed : "Never"
                                        color: ClassicTheme.textSecondary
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
                                        color: ClassicTheme.textMuted
                                    }
                                    Column {
                                        anchors.verticalCenter: parent.verticalCenter
                                        spacing: 3
                                        Text {
                                            text: "PLAY TIME"
                                            color: ClassicTheme.textMuted
                                            font.pixelSize: 12; font.bold: true; font.letterSpacing: 1
                                        }
                                        // Double-click to enter hours played
                                        // elsewhere: hours, Tab, minutes, Enter.
                                        Text {
                                            visible: !detailsRoot.editingPlaytime
                                            text: detailsRoot.gameData && detailsRoot.gameData.playtime
                                                  ? detailsRoot.gameData.playtime : "0m"
                                            color: ClassicTheme.textSecondary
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
                                                color: ClassicTheme.textPrimary
                                                selectionColor: ClassicTheme.accent
                                                selectedTextColor: ClassicTheme.textInverse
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
                                                    color: ClassicTheme.accent
                                                }
                                            }
                                            Text {
                                                text: "h "
                                                color: ClassicTheme.textSecondary
                                                font.pixelSize: 14
                                            }
                                            TextInput {
                                                id: minutesEdit
                                                width: Math.max(16, contentWidth + 2)
                                                color: ClassicTheme.textPrimary
                                                selectionColor: ClassicTheme.accent
                                                selectedTextColor: ClassicTheme.textInverse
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
                                                    color: ClassicTheme.accent
                                                }
                                            }
                                            Text {
                                                text: "m"
                                                color: ClassicTheme.textSecondary
                                                font.pixelSize: 14
                                            }
                                        }

                                        Text {
                                            visible: detailsRoot.playtimeNote !== ""
                                            text: detailsRoot.playtimeNote
                                            color: ClassicTheme.textMuted
                                            font.pixelSize: 12
                                        }
                                    }
                                }
                            }

                            // Played through. Marking an unplayed game also
                            // marks it played, for the Played tab's filter.
                            FinishedToggle {
                                anchors.verticalCenter: parent.verticalCenter
                                checked: detailsRoot.isFinished
                                mouseInControl: detailsRoot.mouseInControl
                                focused: detailsRoot.focusedAction === detailsRoot.actionFinished
                                         && detailsRoot.padInControl && detailsRoot.actionsFocused
                                onToggled: if (detailsRoot.gameData)
                                    detailsRoot.api.toggleFinished(detailsRoot.gameData.name)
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
                            // The Xbox 360's badge spells out "XBOX 360".
                            width: detailsRoot.isXbox360Game ? 68 : detailsRoot.isWiiUGame ? 40 : 28; height: 28

                            readonly property bool fromSteam:
                                !!detailsRoot.gameData && detailsRoot.gameData.source === "Steam"
                            readonly property bool fromEa:
                                !!detailsRoot.gameData && detailsRoot.gameData.isEa === true
                            readonly property bool fromRiot:
                                !!detailsRoot.gameData && detailsRoot.gameData.isRiot === true
                            readonly property bool fromEpic: detailsRoot.isEpicGame
                            readonly property bool fromSwitch: detailsRoot.isSwitchGame
                            readonly property bool from3ds: detailsRoot.isN3dsGame
                            readonly property bool fromDs: detailsRoot.isDsGame
                            readonly property bool fromPs2: detailsRoot.isPs2Game
                            readonly property bool fromPs1: detailsRoot.isPs1Game
                            readonly property bool fromN64: detailsRoot.isN64Game
                            readonly property bool fromNes: detailsRoot.isNesGame
                            readonly property bool fromSnes: detailsRoot.isSnesGame
                            readonly property bool fromA2600: detailsRoot.isA2600Game
                            readonly property bool fromA5200: detailsRoot.isA5200Game
                            readonly property bool fromA7800: detailsRoot.isA7800Game
                            readonly property bool fromJaguar: detailsRoot.isJaguarGame
                            readonly property bool fromSega: detailsRoot.isSegaGame
                            readonly property bool fromSaturn: detailsRoot.isSaturnGame
                            readonly property bool fromDreamcast: detailsRoot.isDreamcastGame
                            readonly property bool fromCdi: detailsRoot.isCdiGame
                            readonly property bool fromGameBoy: detailsRoot.isGameBoyGame
                            readonly property bool fromGameCube: detailsRoot.isGameCubeGame
                            readonly property bool fromWii: detailsRoot.isWiiGame
                            readonly property bool fromWiiU: detailsRoot.isWiiUGame
                            readonly property bool fromXbox: detailsRoot.isXboxGame
                            readonly property bool fromXbox360: detailsRoot.isXbox360Game
                            readonly property bool fromPs3: detailsRoot.isPs3Game
                            readonly property bool fromPs4: detailsRoot.isPs4Game
                            readonly property bool fromPsp: detailsRoot.isPspGame
                            readonly property bool fromVita: detailsRoot.isVitaGame

                            // Decoded at the drawn size, as on the card: the
                            // assets are 256-1000px and alias badly handed over whole.
                            Image {
                                anchors.fill: parent
                                source: sourceMark.fromSteam ? "assets/steam.png"
                                      : sourceMark.fromEpic ? "assets/epic.png"
                                      : sourceMark.fromEa ? "assets/ea.png"
                                      : sourceMark.fromRiot ? "assets/riot.png"
                                      : sourceMark.fromSwitch ? "assets/switch.png"
                                      : sourceMark.from3ds ? "assets/3ds.png"
                                      : sourceMark.fromDs ? "assets/ds.png"
                                      : sourceMark.fromPs2 ? "assets/ps2.png"
                                      : "assets/local.png"
                                sourceSize.width: 28
                                sourceSize.height: 28
                                fillMode: Image.PreserveAspectFit
                                smooth: true
                                visible: !sourceMark.fromPs1 && !sourceMark.fromN64 && !sourceMark.fromNes
                                         && !sourceMark.fromSnes && !sourceMark.fromGameCube
                                         && !sourceMark.fromA2600
                                         && !sourceMark.fromA5200
                                         && !sourceMark.fromA7800
                                         && !sourceMark.fromJaguar
                                         && !sourceMark.fromSega
                                         && !sourceMark.fromSaturn
                                         && !sourceMark.fromDreamcast
                                         && !sourceMark.fromCdi
                                         && !sourceMark.fromGameBoy
                                         && !sourceMark.fromWii && !sourceMark.fromWiiU
                                         && !sourceMark.fromXbox && !sourceMark.fromXbox360
                                         && !sourceMark.fromPs3 && !sourceMark.fromPs4
                                         && !sourceMark.fromPsp
                                         && !sourceMark.fromVita
                                // local.png is white on transparent; dimmed like the card's.
                                opacity: sourceMark.fromSteam || sourceMark.fromEa
                                         || sourceMark.fromRiot || sourceMark.fromEpic
                                         || sourceMark.fromSwitch || sourceMark.from3ds
                                         || sourceMark.fromDs || sourceMark.fromPs2 ? 1.0 : 0.7
                            }

                            // The PS1's mark: a text badge until it has an
                            // asset of its own, as on the card.
                            Rectangle {
                                anchors.centerIn: parent
                                width: 28; height: 17
                                radius: 3
                                color: ClassicTheme.textBody
                                visible: sourceMark.fromPs1
                                Text {
                                    anchors.centerIn: parent
                                    text: "PS1"
                                    color: ClassicTheme.textInverse
                                    font.pixelSize: 11; font.bold: true
                                }
                            }

                            // The N64's mark: a text badge, as the PS1's.
                            Rectangle {
                                anchors.centerIn: parent
                                width: 28; height: 17
                                radius: 3
                                color: ClassicTheme.textBody
                                visible: sourceMark.fromN64
                                Text {
                                    anchors.centerIn: parent
                                    text: "N64"
                                    color: ClassicTheme.textInverse
                                    font.pixelSize: 11; font.bold: true
                                }
                            }

                            // The NES's mark: a text badge, as the N64's.
                            Rectangle {
                                anchors.centerIn: parent
                                width: 28; height: 17
                                radius: 3
                                color: ClassicTheme.textBody
                                visible: sourceMark.fromNes
                                Text {
                                    anchors.centerIn: parent
                                    text: "NES"
                                    color: ClassicTheme.textInverse
                                    font.pixelSize: 11; font.bold: true
                                }
                            }

                            // The SNES's mark: a text badge, a little wider for
                            // its four letters.
                            Rectangle {
                                anchors.centerIn: parent
                                width: 36; height: 17
                                radius: 3
                                color: ClassicTheme.textBody
                                visible: sourceMark.fromSnes
                                Text {
                                    anchors.centerIn: parent
                                    text: "SNES"
                                    color: ClassicTheme.textInverse
                                    font.pixelSize: 11; font.bold: true
                                }
                            }

                            // The Atari 2600's mark: the same badge, "2600".
                            Rectangle {
                                anchors.centerIn: parent
                                width: 36; height: 17
                                radius: 3
                                color: ClassicTheme.textBody
                                visible: sourceMark.fromA2600
                                Text {
                                    anchors.centerIn: parent
                                    text: "2600"
                                    color: ClassicTheme.textInverse
                                    font.pixelSize: 11; font.bold: true
                                }
                            }
                            // The Atari 5200's mark: the same badge, "5200".
                            Rectangle {
                                anchors.centerIn: parent
                                width: 36; height: 17
                                radius: 3
                                color: ClassicTheme.textBody
                                visible: sourceMark.fromA5200
                                Text {
                                    anchors.centerIn: parent
                                    text: "5200"
                                    color: ClassicTheme.textInverse
                                    font.pixelSize: 11; font.bold: true
                                }
                            }
                            // The Atari 7800's mark: the same badge, "7800".
                            Rectangle {
                                anchors.centerIn: parent
                                width: 36; height: 17
                                radius: 3
                                color: ClassicTheme.textBody
                                visible: sourceMark.fromA7800
                                Text {
                                    anchors.centerIn: parent
                                    text: "7800"
                                    color: ClassicTheme.textInverse
                                    font.pixelSize: 11; font.bold: true
                                }
                            }
                            // The Atari Jaguar's mark: the same badge, "JAG".
                            Rectangle {
                                anchors.centerIn: parent
                                width: 36; height: 17
                                radius: 3
                                color: ClassicTheme.textBody
                                visible: sourceMark.fromJaguar
                                Text {
                                    anchors.centerIn: parent
                                    text: "JAG"
                                    color: ClassicTheme.textInverse
                                    font.pixelSize: 11; font.bold: true
                                }
                            }
                            // The Sega consoles' mark: the same badge, as on the card.
                            Rectangle {
                                anchors.centerIn: parent
                                width: 32; height: 17
                                radius: 3
                                color: ClassicTheme.textBody
                                visible: sourceMark.fromSega
                                Text {
                                    anchors.centerIn: parent
                                    text: !detailsRoot.gameData ? ""
                                          : detailsRoot.gameData.source === "Sega CD" ? "SCD"
                                          : detailsRoot.gameData.source === "Sega 32X" ? "32X" : "GEN"
                                    color: ClassicTheme.textInverse
                                    font.pixelSize: 11; font.bold: true
                                }
                            }
                            // The Saturn's mark: the same badge, "SAT".
                            Rectangle {
                                anchors.centerIn: parent
                                width: 32; height: 17
                                radius: 3
                                color: ClassicTheme.textBody
                                visible: sourceMark.fromSaturn
                                Text {
                                    anchors.centerIn: parent
                                    text: "SAT"
                                    color: ClassicTheme.textInverse
                                    font.pixelSize: 11; font.bold: true
                                }
                            }
                            // The Dreamcast's mark: the same badge, "DC".
                            Rectangle {
                                anchors.centerIn: parent
                                width: 32; height: 17
                                radius: 3
                                color: ClassicTheme.textBody
                                visible: sourceMark.fromDreamcast
                                Text {
                                    anchors.centerIn: parent
                                    text: "DC"
                                    color: ClassicTheme.textInverse
                                    font.pixelSize: 11; font.bold: true
                                }
                            }
                            // The CD-i's mark: the same badge, "CDi".
                            Rectangle {
                                anchors.centerIn: parent
                                width: 32; height: 17
                                radius: 3
                                color: ClassicTheme.textBody
                                visible: sourceMark.fromCdi
                                Text {
                                    anchors.centerIn: parent
                                    text: "CDi"
                                    color: ClassicTheme.textInverse
                                    font.pixelSize: 11; font.bold: true
                                }
                            }

                            // The Game Boy's mark: "GB", "GBC" or "GBA", as on the card.
                            Rectangle {
                                anchors.centerIn: parent
                                width: gbMarkText.text.length > 2 ? 32 : 26; height: 17
                                radius: 3
                                color: ClassicTheme.textBody
                                visible: sourceMark.fromGameBoy
                                Text {
                                    id: gbMarkText
                                    anchors.centerIn: parent
                                    text: (detailsRoot.gameData && detailsRoot.gameData.gbModel)
                                          ? detailsRoot.gameData.gbModel : "GB"
                                    color: ClassicTheme.textInverse
                                    font.pixelSize: 11; font.bold: true
                                }
                            }

                            // The GameCube's mark: a text badge, as on the card.
                            Rectangle {
                                anchors.centerIn: parent
                                width: 28; height: 17
                                radius: 3
                                color: ClassicTheme.textBody
                                visible: sourceMark.fromGameCube
                                Text {
                                    anchors.centerIn: parent
                                    text: "GC"
                                    color: ClassicTheme.textInverse
                                    font.pixelSize: 11; font.bold: true
                                }
                            }

                            // The Wii's mark: a text badge, as on the card.
                            Rectangle {
                                anchors.centerIn: parent
                                width: 28; height: 17
                                radius: 3
                                color: ClassicTheme.textBody
                                visible: sourceMark.fromWii
                                Text {
                                    anchors.centerIn: parent
                                    text: "Wii"
                                    color: ClassicTheme.textInverse
                                    font.pixelSize: 11; font.bold: true
                                }
                            }

                            // The Wii U's mark: the Wii's badge, a little wider.
                            Rectangle {
                                anchors.centerIn: parent
                                width: 40; height: 17
                                radius: 3
                                color: ClassicTheme.textBody
                                visible: sourceMark.fromWiiU
                                Text {
                                    anchors.centerIn: parent
                                    text: "Wii U"
                                    color: ClassicTheme.textInverse
                                    font.pixelSize: 11; font.bold: true
                                }
                            }

                            // The original Xbox's mark: a text badge, as on the card.
                            Rectangle {
                                anchors.centerIn: parent
                                width: 36; height: 17
                                radius: 3
                                color: ClassicTheme.textBody
                                visible: sourceMark.fromXbox
                                Text {
                                    anchors.centerIn: parent
                                    text: "XBOX"
                                    color: ClassicTheme.textInverse
                                    font.pixelSize: 11; font.bold: true
                                }
                            }

                            // The PS3's mark: a text badge, as the PS1's.
                            Rectangle {
                                anchors.centerIn: parent
                                width: 28; height: 17
                                radius: 3
                                color: ClassicTheme.textBody
                                visible: sourceMark.fromPs3
                                Text {
                                    anchors.centerIn: parent
                                    text: "PS3"
                                    color: ClassicTheme.textInverse
                                    font.pixelSize: 11; font.bold: true
                                }
                            }

                            // The PS4's mark: a text badge, as the PS1's.
                            Rectangle {
                                anchors.centerIn: parent
                                width: 28; height: 17
                                radius: 3
                                color: ClassicTheme.textBody
                                visible: sourceMark.fromPs4
                                Text {
                                    anchors.centerIn: parent
                                    text: "PS4"
                                    color: ClassicTheme.textInverse
                                    font.pixelSize: 11; font.bold: true
                                }
                            }

                            // The PSP's mark: a text badge, as the PS1's.
                            Rectangle {
                                anchors.centerIn: parent
                                width: 28; height: 17
                                radius: 3
                                color: ClassicTheme.textBody
                                visible: sourceMark.fromPsp
                                Text {
                                    anchors.centerIn: parent
                                    text: "PSP"
                                    color: ClassicTheme.textInverse
                                    font.pixelSize: 11; font.bold: true
                                }
                            }

                            // The PS Vita's mark: a text badge, as the PS1's.
                            Rectangle {
                                anchors.centerIn: parent
                                width: 36; height: 17
                                radius: 3
                                color: ClassicTheme.textBody
                                visible: sourceMark.fromVita
                                Text {
                                    anchors.centerIn: parent
                                    text: "VITA"
                                    color: ClassicTheme.textInverse
                                    font.pixelSize: 11; font.bold: true
                                }
                            }

                            // The Xbox 360's mark: the same badge, spelled out.
                            Rectangle {
                                anchors.centerIn: parent
                                width: 68; height: 17
                                radius: 3
                                color: ClassicTheme.textBody
                                visible: sourceMark.fromXbox360
                                Text {
                                    anchors.centerIn: parent
                                    text: "XBOX 360"
                                    color: ClassicTheme.textInverse
                                    font.pixelSize: 11; font.bold: true
                                }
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
                            restColor: ClassicTheme.epicBg
                            hoverColor: ClassicTheme.epicBgPressed
                            ringColor: ClassicTheme.epicAccent
                            onTriggered: {
                                detailsRoot.api.logEpic("EpicUpdate", "UPDATE pressed for "
                                                        + detailsRoot.gameData.name)
                                detailsRoot.api.updateEpicGame(detailsRoot.epicAppName)
                            }
                        }

                        // Steam games hand off to Steam; a local or emulated one arms the confirm.
                        ActionButton {
                            id: uninstallButton
                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                            visible: detailsRoot.isOwned && !detailsRoot.uninstallArmed
                            // The lid lifts on hover or pad focus. The two PNGs
                            // carry dangerRest and dangerIcon baked in.
                            iconSource: emphasized ? "assets/trash_open.png" : "assets/trash.png"
                            label: "UNINSTALL"
                            hoverColor: ClassicTheme.dangerBg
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

                    // Confirm step — a local or emulated uninstall deletes the game's
                    // files off the disk, so it is never one click. Steam games skip this.
                    Row {
                        id: uninstallConfirm
                        width: parent.width
                        spacing: 14
                        visible: detailsRoot.uninstallArmed

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.min(implicitWidth, uninstallConfirm.width
                                            - deleteButton.width - keepButton.width - 28)
                            wrapMode: Text.Wrap
                            text: detailsRoot.uninstallQuestion
                            color: ClassicTheme.dangerText
                            font.pixelSize: 16
                        }

                        ActionButton {
                            id: deleteButton
                            label: "DELETE"
                            restColor: ClassicTheme.dangerRest
                            hoverColor: ClassicTheme.danger
                            focused: detailsRoot.armedChoice === detailsRoot.armedDelete
                            onTriggered: detailsRoot.confirmUninstall()
                        }

                        ActionButton {
                            id: keepButton
                            label: "CANCEL"
                            hoverColor: ClassicTheme.bgInert
                            labelColor: ClassicTheme.textBody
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
                            color: ClassicTheme.textMuted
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
                            color: ClassicTheme.steamAccent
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

                            width: Math.min(parent.width, 700); height: 55; color: ClassicTheme.bgRaised; radius: 8; border.color: ClassicTheme.borderQuiet
                            Text {
                                anchors { left: parent.left; verticalCenter: parent.verticalCenter; leftMargin: 20 }
                                text: pathBox.installDir !== ""
                                      ? pathBox.installDir
                                      : (detailsRoot.isOwned ? "Unknown Path" : "Not installed")
                                color: ClassicTheme.textSecondary; font.pixelSize: 15; font.italic: true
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
                                color: ClassicTheme.textMuted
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
                                color: localActions.lit ? ClassicTheme.bgEmphasis : "transparent"
                                border.width: 1
                                border.color: localActions.lit ? ClassicTheme.borderStrong : ClassicTheme.borderQuiet
                                Behavior on color { ColorAnimation { duration: 150 } }
                                Behavior on border.color { ColorAnimation { duration: 150 } }

                                Item {
                                    id: folderZone
                                    anchors { left: parent.left; top: parent.top; bottom: parent.bottom }
                                    width: 30
                                    FolderIcon {
                                        anchors { left: parent.left; leftMargin: 7; verticalCenter: parent.verticalCenter }
                                        size: 20
                                        color: folderZoneArea.containsMouse ? ClassicTheme.textPrimary : ClassicTheme.textMuted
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
                                        color: chevronZone.lit ? ClassicTheme.textPrimary : ClassicTheme.textMuted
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
                                        Rectangle { anchors.fill: parent; color: ClassicTheme.bgPanel }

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
                                            color: Qt.alpha(ClassicTheme.bgSurface, 0.45)
                                        }
                                    }

                                    Rectangle {
                                        anchors.fill: parent
                                        radius: 10
                                        color: "transparent"
                                        border.color: ClassicTheme.borderControl
                                        border.width: 1
                                    }
                                }

                                contentItem: Column {
                                    Rectangle {
                                        id: changeExeRow
                                        width: exeMenu.availableWidth
                                        height: 52
                                        radius: 6
                                        color: changeExeArea.containsMouse ? Qt.alpha(ClassicTheme.bgActive, 0.7) : "transparent"
                                        Behavior on color { ColorAnimation { duration: 120 } }

                                        Row {
                                            anchors { left: parent.left; leftMargin: 12; verticalCenter: parent.verticalCenter }
                                            spacing: 12

                                            Text {
                                                anchors.verticalCenter: parent.verticalCenter
                                                text: String.fromCharCode(0xE7AC)   // "Open with"
                                                font.family: detailsRoot.iconFont
                                                font.pixelSize: 16
                                                color: changeExeArea.containsMouse ? ClassicTheme.textPrimary : ClassicTheme.textSecondary
                                                Behavior on color { ColorAnimation { duration: 120 } }
                                            }
                                            Column {
                                                anchors.verticalCenter: parent.verticalCenter
                                                spacing: 2
                                                Text {
                                                    text: "Change executable"
                                                    color: ClassicTheme.textBody
                                                    font.pixelSize: 14
                                                }
                                                Text {
                                                    width: changeExeRow.width - 52
                                                    visible: pathBox.exeName !== ""
                                                    text: pathBox.exeName
                                                    color: ClassicTheme.textFaint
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
                                color: openFolderArea.containsMouse ? ClassicTheme.bgEmphasis : "transparent"
                                border.width: 1
                                border.color: openFolderArea.containsMouse ? ClassicTheme.borderStrong : "transparent"

                                Behavior on color { ColorAnimation { duration: 150 } }
                                Behavior on border.color { ColorAnimation { duration: 150 } }

                                FolderIcon {
                                    anchors.centerIn: parent
                                    size: 20
                                    color: openFolderArea.containsMouse ? ClassicTheme.textPrimary : ClassicTheme.textMuted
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

                        // ── Switch, DS, PS1, PS2, PSP, N64, NES, SNES, Atari 2600, Atari 5200, Atari 7800, Atari Jaguar, Genesis, Sega 32X, Sega CD, Saturn, Dreamcast, CD-i, Game Boy, GBA or GameCube: the emulator PLAY starts it in
                        // Mouse only, like the store mark and UPDATE.
                        SectionTitle {
                            visible: switchPick.visible || dsPick.visible || ps1Pick.visible || pspPick.visible
                                     || ps2Pick.visible || n64Pick.visible || nesPick.visible
                                     || snesPick.visible || a2600Pick.visible || a5200Pick.visible || a7800Pick.visible || jaguarPick.visible || genesisPick.visible || saturnPick.visible || dreamcastPick.visible || cdiPick.visible || gbPick.visible || gcPick.visible || wiiHint.visible
                                     || wiiuHint.visible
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
                                    color: choiceChip.selected ? ClassicTheme.accent
                                         : (choiceArea.containsMouse ? ClassicTheme.bgEmphasis : ClassicTheme.bgRaised)
                                    border.color: choiceChip.selected ? ClassicTheme.focusRing : ClassicTheme.borderControl
                                    Behavior on color { ColorAnimation { duration: 150 } }

                                    Text {
                                        id: choiceText
                                        anchors.centerIn: parent
                                        text: choiceChip.modelData.label
                                        font.pixelSize: 13
                                        color: choiceChip.selected ? ClassicTheme.textInverse : ClassicTheme.textSecondary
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
                            color: ClassicTheme.textMuted
                            font.pixelSize: 14
                        }

                        // ── 3DS: Azahar starts it, so there is nothing to pick ──
                        Text {
                            visible: detailsRoot.isN3dsGame && pathBox.inLibrary
                                     && (!detailsRoot.api || detailsRoot.api.n3dsEmulators.length === 0)
                            text: "No 3DS emulator set up yet. Add Azahar in Settings, under Emulators."
                            color: ClassicTheme.textMuted
                            font.pixelSize: 14
                        }

                        // ── Xbox: xemu starts it, so there is nothing to pick ──
                        Text {
                            visible: detailsRoot.isXboxGame && pathBox.inLibrary
                                     && (!detailsRoot.api || detailsRoot.api.xboxEmulators.length === 0)
                            text: "No Xbox emulator set up yet. Add xemu in Settings, under Emulators."
                            color: ClassicTheme.textMuted
                            font.pixelSize: 14
                        }

                        // ── Xbox 360: Xenia Manager (or Xenia) starts it ──
                        Text {
                            visible: detailsRoot.isXbox360Game && pathBox.inLibrary
                                     && (!detailsRoot.api || detailsRoot.api.xbox360Emulators.length === 0)
                            text: "No Xbox 360 emulator set up yet. Add Xenia or Xenia Manager in Settings, under Emulators."
                            color: ClassicTheme.textMuted
                            font.pixelSize: 14
                        }

                        // ── PS Vita: Vita3K starts it ──
                        Text {
                            visible: detailsRoot.isVitaGame && pathBox.inLibrary
                                     && (!detailsRoot.api || detailsRoot.api.vitaEmulators.length === 0)
                            text: "No PS Vita emulator set up yet. Add Vita3K in Settings, under Emulators."
                            color: ClassicTheme.textMuted
                            font.pixelSize: 14
                        }

                        // ── PS4: shadPS4 starts it ──
                        Text {
                            visible: detailsRoot.isPs4Game && pathBox.inLibrary
                                     && (!detailsRoot.api || detailsRoot.api.ps4Emulators.length === 0)
                            text: "No PS4 emulator set up yet. Add shadPS4 in Settings, under Emulators."
                            color: ClassicTheme.textMuted
                            font.pixelSize: 14
                        }

                        // ── PS3: RPCS3 starts it ──
                        Text {
                            visible: detailsRoot.isPs3Game && pathBox.inLibrary
                                     && (!detailsRoot.api || detailsRoot.api.ps3Emulators.length === 0)
                            text: "No PS3 emulator set up yet. Add RPCS3 in Settings, under Emulators."
                            color: ClassicTheme.textMuted
                            font.pixelSize: 14
                        }

                        // DS: the same picker over the DS emulators, a RetroArch
                        // row per DS core.
                        Flow {
                            id: dsPick
                            width: Math.min(parent.width, 700)
                            spacing: 8
                            visible: detailsRoot.isDsGame && pathBox.inLibrary

                            property int revision: 0
                            readonly property string chosen: {
                                dsPick.revision
                                const g = detailsRoot.gameData
                                return (detailsRoot.api && g && g.source === "DS")
                                    ? detailsRoot.api.gameDsEmulator(g.installDir || "") : ""
                            }

                            function refresh() { dsPick.revision++ }

                            Connections {
                                target: detailsRoot.api
                                function onDsEmulatorsChanged() { dsPick.refresh() }
                            }

                            readonly property var choices: {
                                const list = detailsRoot.api ? detailsRoot.api.dsEmulators : []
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
                                model: dsPick.choices
                                delegate: Rectangle {
                                    id: dsChip
                                    required property var modelData
                                    readonly property bool selected: dsPick.chosen === dsChip.modelData.id
                                    width: dsChipText.implicitWidth + 32
                                    height: 34; radius: 17
                                    color: dsChip.selected ? ClassicTheme.accent
                                         : (dsChipArea.containsMouse ? ClassicTheme.bgEmphasis : ClassicTheme.bgRaised)
                                    border.color: dsChip.selected ? ClassicTheme.focusRing : ClassicTheme.borderControl
                                    Behavior on color { ColorAnimation { duration: 150 } }

                                    Text {
                                        id: dsChipText
                                        anchors.centerIn: parent
                                        text: dsChip.modelData.label
                                        font.pixelSize: 13
                                        color: dsChip.selected ? ClassicTheme.textInverse : ClassicTheme.textSecondary
                                    }
                                    MouseArea {
                                        id: dsChipArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (!detailsRoot.api) return
                                            detailsRoot.api.setGameDsEmulator(pathBox.installDir,
                                                                              dsChip.modelData.id)
                                            dsPick.refresh()
                                        }
                                    }
                                }
                            }
                        }

                        Text {
                            visible: dsPick.visible && dsPick.choices.length <= 1
                            text: "No DS emulator set up yet. Add melonDS, DeSmuME or RetroArch in "
                                  + "Settings, under Emulators."
                            color: ClassicTheme.textMuted
                            font.pixelSize: 14
                        }

                        // PS1: the same picker over DuckStation and RetroArch's PS1 cores.
                        Flow {
                            id: ps1Pick
                            width: Math.min(parent.width, 700)
                            spacing: 8
                            visible: detailsRoot.isPs1Game && pathBox.inLibrary

                            property int revision: 0
                            readonly property string chosen: {
                                ps1Pick.revision
                                const g = detailsRoot.gameData
                                return (detailsRoot.api && g && g.source === "PS1")
                                    ? detailsRoot.api.gamePs1Emulator(g.installDir || "") : ""
                            }

                            function refresh() { ps1Pick.revision++ }

                            Connections {
                                target: detailsRoot.api
                                function onPs1EmulatorsChanged() { ps1Pick.refresh() }
                            }

                            readonly property var choices: {
                                const list = detailsRoot.api ? detailsRoot.api.ps1Emulators : []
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
                                model: ps1Pick.choices
                                delegate: Rectangle {
                                    id: ps1Chip
                                    required property var modelData
                                    readonly property bool selected: ps1Pick.chosen === ps1Chip.modelData.id
                                    width: ps1ChipText.implicitWidth + 32
                                    height: 34; radius: 17
                                    color: ps1Chip.selected ? ClassicTheme.accent
                                         : (ps1ChipArea.containsMouse ? ClassicTheme.bgEmphasis : ClassicTheme.bgRaised)
                                    border.color: ps1Chip.selected ? ClassicTheme.focusRing : ClassicTheme.borderControl
                                    Behavior on color { ColorAnimation { duration: 150 } }

                                    Text {
                                        id: ps1ChipText
                                        anchors.centerIn: parent
                                        text: ps1Chip.modelData.label
                                        font.pixelSize: 13
                                        color: ps1Chip.selected ? ClassicTheme.textInverse : ClassicTheme.textSecondary
                                    }
                                    MouseArea {
                                        id: ps1ChipArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (!detailsRoot.api) return
                                            detailsRoot.api.setGamePs1Emulator(pathBox.installDir,
                                                                              ps1Chip.modelData.id)
                                            ps1Pick.refresh()
                                        }
                                    }
                                }
                            }
                        }

                        Text {
                            visible: ps1Pick.visible && ps1Pick.choices.length <= 1
                            text: "No PS1 emulator set up yet. Add DuckStation or RetroArch in "
                                  + "Settings, under Emulators."
                            color: ClassicTheme.textMuted
                            font.pixelSize: 14
                        }

                        // PSP: the same picker over PPSSPP and RetroArch's PPSSPP core.
                        Flow {
                            id: pspPick
                            width: Math.min(parent.width, 700)
                            spacing: 8
                            visible: detailsRoot.isPspGame && pathBox.inLibrary

                            property int revision: 0
                            readonly property string chosen: {
                                pspPick.revision
                                const g = detailsRoot.gameData
                                return (detailsRoot.api && g && g.source === "PSP")
                                    ? detailsRoot.api.gamePspEmulator(g.installDir || "") : ""
                            }

                            function refresh() { pspPick.revision++ }

                            Connections {
                                target: detailsRoot.api
                                function onPspEmulatorsChanged() { pspPick.refresh() }
                            }

                            readonly property var choices: {
                                const list = detailsRoot.api ? detailsRoot.api.pspEmulators : []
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
                                model: pspPick.choices
                                delegate: Rectangle {
                                    id: pspChip
                                    required property var modelData
                                    readonly property bool selected: pspPick.chosen === pspChip.modelData.id
                                    width: pspChipText.implicitWidth + 32
                                    height: 34; radius: 17
                                    color: pspChip.selected ? ClassicTheme.accent
                                         : (pspChipArea.containsMouse ? ClassicTheme.bgEmphasis : ClassicTheme.bgRaised)
                                    border.color: pspChip.selected ? ClassicTheme.focusRing : ClassicTheme.borderControl
                                    Behavior on color { ColorAnimation { duration: 150 } }

                                    Text {
                                        id: pspChipText
                                        anchors.centerIn: parent
                                        text: pspChip.modelData.label
                                        font.pixelSize: 13
                                        color: pspChip.selected ? ClassicTheme.textInverse : ClassicTheme.textSecondary
                                    }
                                    MouseArea {
                                        id: pspChipArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (!detailsRoot.api) return
                                            detailsRoot.api.setGamePspEmulator(pathBox.installDir,
                                                                              pspChip.modelData.id)
                                            pspPick.refresh()
                                        }
                                    }
                                }
                            }
                        }

                        Text {
                            visible: pspPick.visible && pspPick.choices.length <= 1
                            text: "No PSP emulator set up yet. Add PPSSPP or RetroArch in "
                                  + "Settings, under Emulators."
                            color: ClassicTheme.textMuted
                            font.pixelSize: 14
                        }

                        // N64: the same picker over Gopher64 and RetroArch's N64 cores.
                        Flow {
                            id: n64Pick
                            width: Math.min(parent.width, 700)
                            spacing: 8
                            visible: detailsRoot.isN64Game && pathBox.inLibrary

                            property int revision: 0
                            readonly property string chosen: {
                                n64Pick.revision
                                const g = detailsRoot.gameData
                                return (detailsRoot.api && g && g.source === "N64")
                                    ? detailsRoot.api.gameN64Emulator(g.installDir || "") : ""
                            }

                            function refresh() { n64Pick.revision++ }

                            Connections {
                                target: detailsRoot.api
                                function onN64EmulatorsChanged() { n64Pick.refresh() }
                            }

                            readonly property var choices: {
                                const list = detailsRoot.api ? detailsRoot.api.n64Emulators : []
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
                                model: n64Pick.choices
                                delegate: Rectangle {
                                    id: n64Chip
                                    required property var modelData
                                    readonly property bool selected: n64Pick.chosen === n64Chip.modelData.id
                                    width: n64ChipText.implicitWidth + 32
                                    height: 34; radius: 17
                                    color: n64Chip.selected ? ClassicTheme.accent
                                         : (n64ChipArea.containsMouse ? ClassicTheme.bgEmphasis : ClassicTheme.bgRaised)
                                    border.color: n64Chip.selected ? ClassicTheme.focusRing : ClassicTheme.borderControl
                                    Behavior on color { ColorAnimation { duration: 150 } }

                                    Text {
                                        id: n64ChipText
                                        anchors.centerIn: parent
                                        text: n64Chip.modelData.label
                                        font.pixelSize: 13
                                        color: n64Chip.selected ? ClassicTheme.textInverse : ClassicTheme.textSecondary
                                    }
                                    MouseArea {
                                        id: n64ChipArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (!detailsRoot.api) return
                                            detailsRoot.api.setGameN64Emulator(pathBox.installDir,
                                                                              n64Chip.modelData.id)
                                            n64Pick.refresh()
                                        }
                                    }
                                }
                            }
                        }

                        Text {
                            visible: n64Pick.visible && n64Pick.choices.length <= 1
                            text: "No N64 emulator set up yet. Add Gopher64 or RetroArch in "
                                  + "Settings, under Emulators."
                            color: ClassicTheme.textMuted
                            font.pixelSize: 14
                        }

                        // NES: the same picker over Mesen and RetroArch's NES cores.
                        Flow {
                            id: nesPick
                            width: Math.min(parent.width, 700)
                            spacing: 8
                            visible: detailsRoot.isNesGame && pathBox.inLibrary

                            property int revision: 0
                            readonly property string chosen: {
                                nesPick.revision
                                const g = detailsRoot.gameData
                                return (detailsRoot.api && g && g.source === "NES")
                                    ? detailsRoot.api.gameNesEmulator(g.installDir || "") : ""
                            }

                            function refresh() { nesPick.revision++ }

                            Connections {
                                target: detailsRoot.api
                                function onNesEmulatorsChanged() { nesPick.refresh() }
                            }

                            readonly property var choices: {
                                const list = detailsRoot.api ? detailsRoot.api.nesEmulators : []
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
                                model: nesPick.choices
                                delegate: Rectangle {
                                    id: nesChip
                                    required property var modelData
                                    readonly property bool selected: nesPick.chosen === nesChip.modelData.id
                                    width: nesChipText.implicitWidth + 32
                                    height: 34; radius: 17
                                    color: nesChip.selected ? ClassicTheme.accent
                                         : (nesChipArea.containsMouse ? ClassicTheme.bgEmphasis : ClassicTheme.bgRaised)
                                    border.color: nesChip.selected ? ClassicTheme.focusRing : ClassicTheme.borderControl
                                    Behavior on color { ColorAnimation { duration: 150 } }

                                    Text {
                                        id: nesChipText
                                        anchors.centerIn: parent
                                        text: nesChip.modelData.label
                                        font.pixelSize: 13
                                        color: nesChip.selected ? ClassicTheme.textInverse : ClassicTheme.textSecondary
                                    }
                                    MouseArea {
                                        id: nesChipArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (!detailsRoot.api) return
                                            detailsRoot.api.setGameNesEmulator(pathBox.installDir,
                                                                              nesChip.modelData.id)
                                            nesPick.refresh()
                                        }
                                    }
                                }
                            }
                        }

                        Text {
                            visible: nesPick.visible && nesPick.choices.length <= 1
                            text: "No NES emulator set up yet. Add Mesen or RetroArch in "
                                  + "Settings, under Emulators."
                            color: ClassicTheme.textMuted
                            font.pixelSize: 14
                        }

                        // SNES: the same picker over Snes9x, bsnes, Mesen and RetroArch's SNES cores.
                        Flow {
                            id: snesPick
                            width: Math.min(parent.width, 700)
                            spacing: 8
                            visible: detailsRoot.isSnesGame && pathBox.inLibrary

                            property int revision: 0
                            readonly property string chosen: {
                                snesPick.revision
                                const g = detailsRoot.gameData
                                return (detailsRoot.api && g && g.source === "SNES")
                                    ? detailsRoot.api.gameSnesEmulator(g.installDir || "") : ""
                            }

                            function refresh() { snesPick.revision++ }

                            Connections {
                                target: detailsRoot.api
                                function onSnesEmulatorsChanged() { snesPick.refresh() }
                            }

                            readonly property var choices: {
                                const list = detailsRoot.api ? detailsRoot.api.snesEmulators : []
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
                                model: snesPick.choices
                                delegate: Rectangle {
                                    id: snesChip
                                    required property var modelData
                                    readonly property bool selected: snesPick.chosen === snesChip.modelData.id
                                    width: snesChipText.implicitWidth + 32
                                    height: 34; radius: 17
                                    color: snesChip.selected ? ClassicTheme.accent
                                         : (snesChipArea.containsMouse ? ClassicTheme.bgEmphasis : ClassicTheme.bgRaised)
                                    border.color: snesChip.selected ? ClassicTheme.focusRing : ClassicTheme.borderControl
                                    Behavior on color { ColorAnimation { duration: 150 } }

                                    Text {
                                        id: snesChipText
                                        anchors.centerIn: parent
                                        text: snesChip.modelData.label
                                        font.pixelSize: 13
                                        color: snesChip.selected ? ClassicTheme.textInverse : ClassicTheme.textSecondary
                                    }
                                    MouseArea {
                                        id: snesChipArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (!detailsRoot.api) return
                                            detailsRoot.api.setGameSnesEmulator(pathBox.installDir,
                                                                               snesChip.modelData.id)
                                            snesPick.refresh()
                                        }
                                    }
                                }
                            }
                        }

                        Text {
                            visible: snesPick.visible && snesPick.choices.length <= 1
                            text: "No SNES emulator set up yet. Add Snes9x, bsnes, Mesen or RetroArch in "
                                  + "Settings, under Emulators."
                            color: ClassicTheme.textMuted
                            font.pixelSize: 14
                        }

                        // Atari 2600: the same picker over Stella and RetroArch's Stella core.
                        Flow {
                            id: a2600Pick
                            width: Math.min(parent.width, 700)
                            spacing: 8
                            visible: detailsRoot.isA2600Game && pathBox.inLibrary

                            property int revision: 0
                            readonly property string chosen: {
                                a2600Pick.revision
                                const g = detailsRoot.gameData
                                return (detailsRoot.api && g && g.source === "Atari 2600")
                                    ? detailsRoot.api.gameA2600Emulator(g.installDir || "") : ""
                            }

                            function refresh() { a2600Pick.revision++ }

                            Connections {
                                target: detailsRoot.api
                                function onA2600EmulatorsChanged() { a2600Pick.refresh() }
                            }

                            readonly property var choices: {
                                const list = detailsRoot.api ? detailsRoot.api.a2600Emulators : []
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
                                model: a2600Pick.choices
                                delegate: Rectangle {
                                    id: a2600Chip
                                    required property var modelData
                                    readonly property bool selected: a2600Pick.chosen === a2600Chip.modelData.id
                                    width: a2600ChipText.implicitWidth + 32
                                    height: 34; radius: 17
                                    color: a2600Chip.selected ? ClassicTheme.accent
                                         : (a2600ChipArea.containsMouse ? ClassicTheme.bgEmphasis : ClassicTheme.bgRaised)
                                    border.color: a2600Chip.selected ? ClassicTheme.focusRing : ClassicTheme.borderControl
                                    Behavior on color { ColorAnimation { duration: 150 } }

                                    Text {
                                        id: a2600ChipText
                                        anchors.centerIn: parent
                                        text: a2600Chip.modelData.label
                                        font.pixelSize: 13
                                        color: a2600Chip.selected ? ClassicTheme.textInverse : ClassicTheme.textSecondary
                                    }
                                    MouseArea {
                                        id: a2600ChipArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (!detailsRoot.api) return
                                            detailsRoot.api.setGameA2600Emulator(pathBox.installDir,
                                                                               a2600Chip.modelData.id)
                                            a2600Pick.refresh()
                                        }
                                    }
                                }
                            }
                        }

                        Text {
                            visible: a2600Pick.visible && a2600Pick.choices.length <= 1
                            text: "No Atari 2600 emulator set up yet. Add Stella or RetroArch in "
                                  + "Settings, under Emulators."
                            color: ClassicTheme.textMuted
                            font.pixelSize: 14
                        }

                        // Atari 5200: the same picker over Altirra and RetroArch's a5200 core.
                        Flow {
                            id: a5200Pick
                            width: Math.min(parent.width, 700)
                            spacing: 8
                            visible: detailsRoot.isA5200Game && pathBox.inLibrary

                            property int revision: 0
                            readonly property string chosen: {
                                a5200Pick.revision
                                const g = detailsRoot.gameData
                                return (detailsRoot.api && g && g.source === "Atari 5200")
                                    ? detailsRoot.api.gameA5200Emulator(g.installDir || "") : ""
                            }

                            function refresh() { a5200Pick.revision++ }

                            Connections {
                                target: detailsRoot.api
                                function onA5200EmulatorsChanged() { a5200Pick.refresh() }
                            }

                            readonly property var choices: {
                                const list = detailsRoot.api ? detailsRoot.api.a5200Emulators : []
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
                                model: a5200Pick.choices
                                delegate: Rectangle {
                                    id: a5200Chip
                                    required property var modelData
                                    readonly property bool selected: a5200Pick.chosen === a5200Chip.modelData.id
                                    width: a5200ChipText.implicitWidth + 32
                                    height: 34; radius: 17
                                    color: a5200Chip.selected ? ClassicTheme.accent
                                         : (a5200ChipArea.containsMouse ? ClassicTheme.bgEmphasis : ClassicTheme.bgRaised)
                                    border.color: a5200Chip.selected ? ClassicTheme.focusRing : ClassicTheme.borderControl
                                    Behavior on color { ColorAnimation { duration: 150 } }

                                    Text {
                                        id: a5200ChipText
                                        anchors.centerIn: parent
                                        text: a5200Chip.modelData.label
                                        font.pixelSize: 13
                                        color: a5200Chip.selected ? ClassicTheme.textInverse : ClassicTheme.textSecondary
                                    }
                                    MouseArea {
                                        id: a5200ChipArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (!detailsRoot.api) return
                                            detailsRoot.api.setGameA5200Emulator(pathBox.installDir,
                                                                               a5200Chip.modelData.id)
                                            a5200Pick.refresh()
                                        }
                                    }
                                }
                            }
                        }

                        Text {
                            visible: a5200Pick.visible && a5200Pick.choices.length <= 1
                            text: "No Atari 5200 emulator set up yet. Add Altirra or RetroArch in "
                                  + "Settings, under Emulators."
                            color: ClassicTheme.textMuted
                            font.pixelSize: 14
                        }

                        // Atari 7800: the same picker over A7800 and RetroArch's ProSystem core.
                        Flow {
                            id: a7800Pick
                            width: Math.min(parent.width, 700)
                            spacing: 8
                            visible: detailsRoot.isA7800Game && pathBox.inLibrary

                            property int revision: 0
                            readonly property string chosen: {
                                a7800Pick.revision
                                const g = detailsRoot.gameData
                                return (detailsRoot.api && g && g.source === "Atari 7800")
                                    ? detailsRoot.api.gameA7800Emulator(g.installDir || "") : ""
                            }

                            function refresh() { a7800Pick.revision++ }

                            Connections {
                                target: detailsRoot.api
                                function onA7800EmulatorsChanged() { a7800Pick.refresh() }
                            }

                            readonly property var choices: {
                                const list = detailsRoot.api ? detailsRoot.api.a7800Emulators : []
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
                                model: a7800Pick.choices
                                delegate: Rectangle {
                                    id: a7800Chip
                                    required property var modelData
                                    readonly property bool selected: a7800Pick.chosen === a7800Chip.modelData.id
                                    width: a7800ChipText.implicitWidth + 32
                                    height: 34; radius: 17
                                    color: a7800Chip.selected ? ClassicTheme.accent
                                         : (a7800ChipArea.containsMouse ? ClassicTheme.bgEmphasis : ClassicTheme.bgRaised)
                                    border.color: a7800Chip.selected ? ClassicTheme.focusRing : ClassicTheme.borderControl
                                    Behavior on color { ColorAnimation { duration: 150 } }

                                    Text {
                                        id: a7800ChipText
                                        anchors.centerIn: parent
                                        text: a7800Chip.modelData.label
                                        font.pixelSize: 13
                                        color: a7800Chip.selected ? ClassicTheme.textInverse : ClassicTheme.textSecondary
                                    }
                                    MouseArea {
                                        id: a7800ChipArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (!detailsRoot.api) return
                                            detailsRoot.api.setGameA7800Emulator(pathBox.installDir,
                                                                               a7800Chip.modelData.id)
                                            a7800Pick.refresh()
                                        }
                                    }
                                }
                            }
                        }

                        Text {
                            visible: a7800Pick.visible && a7800Pick.choices.length <= 1
                            text: "No Atari 7800 emulator set up yet. Add A7800 or RetroArch in "
                                  + "Settings, under Emulators."
                            color: ClassicTheme.textMuted
                            font.pixelSize: 14
                        }

                        // Atari Jaguar: the same picker over BigPEmu and RetroArch's Virtual Jaguar
                        // core -- only the ones that play this game: a Jaguar CD is BigPEmu's alone
                        // unless the core's build plays them.
                        Flow {
                            id: jaguarPick
                            width: Math.min(parent.width, 700)
                            spacing: 8
                            visible: detailsRoot.isJaguarGame && pathBox.inLibrary

                            property int revision: 0
                            readonly property string chosen: {
                                jaguarPick.revision
                                const g = detailsRoot.gameData
                                return (detailsRoot.api && g && g.source === "Atari Jaguar")
                                    ? detailsRoot.api.gameJaguarEmulator(g.installDir || "") : ""
                            }

                            function refresh() { jaguarPick.revision++ }

                            Connections {
                                target: detailsRoot.api
                                function onJaguarEmulatorsChanged() { jaguarPick.refresh() }
                            }

                            readonly property var choices: {
                                const all = detailsRoot.api ? detailsRoot.api.jaguarEmulators : []
                                const g = detailsRoot.gameData
                                const plays = detailsRoot.api && g
                                    ? detailsRoot.api.jaguarEmulatorsFor(g.installDir || "") : []
                                const list = all.filter(e => plays.indexOf(e.id) >= 0)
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
                                model: jaguarPick.choices
                                delegate: Rectangle {
                                    id: jaguarChip
                                    required property var modelData
                                    readonly property bool selected: jaguarPick.chosen === jaguarChip.modelData.id
                                    width: jaguarChipText.implicitWidth + 32
                                    height: 34; radius: 17
                                    color: jaguarChip.selected ? ClassicTheme.accent
                                         : (jaguarChipArea.containsMouse ? ClassicTheme.bgEmphasis : ClassicTheme.bgRaised)
                                    border.color: jaguarChip.selected ? ClassicTheme.focusRing : ClassicTheme.borderControl
                                    Behavior on color { ColorAnimation { duration: 150 } }

                                    Text {
                                        id: jaguarChipText
                                        anchors.centerIn: parent
                                        text: jaguarChip.modelData.label
                                        font.pixelSize: 13
                                        color: jaguarChip.selected ? ClassicTheme.textInverse : ClassicTheme.textSecondary
                                    }
                                    MouseArea {
                                        id: jaguarChipArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (!detailsRoot.api) return
                                            detailsRoot.api.setGameJaguarEmulator(pathBox.installDir,
                                                                               jaguarChip.modelData.id)
                                            jaguarPick.refresh()
                                        }
                                    }
                                }
                            }
                        }

                        Text {
                            visible: jaguarPick.visible && jaguarPick.choices.length <= 1
                            text: "No emulator set up yet that plays this game. Add BigPEmu or RetroArch in "
                                  + "Settings, under Emulators."
                            color: ClassicTheme.textMuted
                            font.pixelSize: 14
                        }

                        // Genesis, 32X and Sega CD: the same picker over BlastEm, ares, Kega
                        // Fusion and RetroArch's cores -- only the ones that play this
                        // game's console.
                        Flow {
                            id: genesisPick
                            width: Math.min(parent.width, 700)
                            spacing: 8
                            visible: detailsRoot.isSegaGame && pathBox.inLibrary

                            property int revision: 0
                            readonly property string chosen: {
                                genesisPick.revision
                                const g = detailsRoot.gameData
                                return (detailsRoot.api && detailsRoot.isSegaGame)
                                    ? detailsRoot.api.gameGenesisEmulator(g.installDir || "") : ""
                            }

                            function refresh() { genesisPick.revision++ }

                            Connections {
                                target: detailsRoot.api
                                function onGenesisEmulatorsChanged() { genesisPick.refresh() }
                            }

                            readonly property var choices: {
                                genesisPick.revision
                                const list = (detailsRoot.api && detailsRoot.isSegaGame)
                                    ? detailsRoot.api.genesisEmulatorsFor(detailsRoot.gameData.source) : []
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
                                model: genesisPick.choices
                                delegate: Rectangle {
                                    id: genesisChip
                                    required property var modelData
                                    readonly property bool selected: genesisPick.chosen === genesisChip.modelData.id
                                    width: genesisChipText.implicitWidth + 32
                                    height: 34; radius: 17
                                    color: genesisChip.selected ? ClassicTheme.accent
                                         : (genesisChipArea.containsMouse ? ClassicTheme.bgEmphasis : ClassicTheme.bgRaised)
                                    border.color: genesisChip.selected ? ClassicTheme.focusRing : ClassicTheme.borderControl
                                    Behavior on color { ColorAnimation { duration: 150 } }

                                    Text {
                                        id: genesisChipText
                                        anchors.centerIn: parent
                                        text: genesisChip.modelData.label
                                        font.pixelSize: 13
                                        color: genesisChip.selected ? ClassicTheme.textInverse : ClassicTheme.textSecondary
                                    }
                                    MouseArea {
                                        id: genesisChipArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (!detailsRoot.api) return
                                            detailsRoot.api.setGameGenesisEmulator(pathBox.installDir,
                                                                                 genesisChip.modelData.id,
                                                                                 detailsRoot.gameData.source)
                                            genesisPick.refresh()
                                        }
                                    }
                                }
                            }
                        }

                        Text {
                            visible: genesisPick.visible && genesisPick.choices.length <= 1
                            text: "No emulator set up yet that plays this. Add BlastEm, ares, Kega Fusion "
                                  + "or RetroArch in Settings, under Emulators."
                            color: ClassicTheme.textMuted
                            font.pixelSize: 14
                        }

                        // Saturn: the same picker over Ymir, YabaSanshiro, Mednafen and
                        // RetroArch's four Saturn cores.
                        Flow {
                            id: saturnPick
                            width: Math.min(parent.width, 700)
                            spacing: 8
                            visible: detailsRoot.isSaturnGame && pathBox.inLibrary

                            property int revision: 0
                            readonly property string chosen: {
                                saturnPick.revision
                                const g = detailsRoot.gameData
                                return (detailsRoot.api && g && g.source === "Saturn")
                                    ? detailsRoot.api.gameSaturnEmulator(g.installDir || "") : ""
                            }

                            function refresh() { saturnPick.revision++ }

                            Connections {
                                target: detailsRoot.api
                                function onSaturnEmulatorsChanged() { saturnPick.refresh() }
                            }

                            readonly property var choices: {
                                const list = detailsRoot.api ? detailsRoot.api.saturnEmulators : []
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
                                model: saturnPick.choices
                                delegate: Rectangle {
                                    id: saturnChip
                                    required property var modelData
                                    readonly property bool selected: saturnPick.chosen === saturnChip.modelData.id
                                    width: saturnChipText.implicitWidth + 32
                                    height: 34; radius: 17
                                    color: saturnChip.selected ? ClassicTheme.accent
                                         : (saturnChipArea.containsMouse ? ClassicTheme.bgEmphasis : ClassicTheme.bgRaised)
                                    border.color: saturnChip.selected ? ClassicTheme.focusRing : ClassicTheme.borderControl
                                    Behavior on color { ColorAnimation { duration: 150 } }

                                    Text {
                                        id: saturnChipText
                                        anchors.centerIn: parent
                                        text: saturnChip.modelData.label
                                        font.pixelSize: 13
                                        color: saturnChip.selected ? ClassicTheme.textInverse : ClassicTheme.textSecondary
                                    }
                                    MouseArea {
                                        id: saturnChipArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (!detailsRoot.api) return
                                            detailsRoot.api.setGameSaturnEmulator(pathBox.installDir,
                                                                               saturnChip.modelData.id)
                                            saturnPick.refresh()
                                        }
                                    }
                                }
                            }
                        }

                        Text {
                            visible: saturnPick.visible && saturnPick.choices.length <= 1
                            text: "No Saturn emulator set up yet. Add Ymir, YabaSanshiro, Mednafen or RetroArch in "
                                  + "Settings, under Emulators."
                            color: ClassicTheme.textMuted
                            font.pixelSize: 14
                        }

                        // Dreamcast: the same picker over Flycast and RetroArch's Flycast
                        // core.
                        Flow {
                            id: dreamcastPick
                            width: Math.min(parent.width, 700)
                            spacing: 8
                            visible: detailsRoot.isDreamcastGame && pathBox.inLibrary

                            property int revision: 0
                            readonly property string chosen: {
                                dreamcastPick.revision
                                const g = detailsRoot.gameData
                                return (detailsRoot.api && g && g.source === "Dreamcast")
                                    ? detailsRoot.api.gameDreamcastEmulator(g.installDir || "") : ""
                            }

                            function refresh() { dreamcastPick.revision++ }

                            Connections {
                                target: detailsRoot.api
                                function onDreamcastEmulatorsChanged() { dreamcastPick.refresh() }
                            }

                            readonly property var choices: {
                                const list = detailsRoot.api ? detailsRoot.api.dreamcastEmulators : []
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
                                model: dreamcastPick.choices
                                delegate: Rectangle {
                                    id: dreamcastChip
                                    required property var modelData
                                    readonly property bool selected: dreamcastPick.chosen === dreamcastChip.modelData.id
                                    width: dreamcastChipText.implicitWidth + 32
                                    height: 34; radius: 17
                                    color: dreamcastChip.selected ? ClassicTheme.accent
                                         : (dreamcastChipArea.containsMouse ? ClassicTheme.bgEmphasis : ClassicTheme.bgRaised)
                                    border.color: dreamcastChip.selected ? ClassicTheme.focusRing : ClassicTheme.borderControl
                                    Behavior on color { ColorAnimation { duration: 150 } }

                                    Text {
                                        id: dreamcastChipText
                                        anchors.centerIn: parent
                                        text: dreamcastChip.modelData.label
                                        font.pixelSize: 13
                                        color: dreamcastChip.selected ? ClassicTheme.textInverse : ClassicTheme.textSecondary
                                    }
                                    MouseArea {
                                        id: dreamcastChipArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (!detailsRoot.api) return
                                            detailsRoot.api.setGameDreamcastEmulator(pathBox.installDir,
                                                                               dreamcastChip.modelData.id)
                                            dreamcastPick.refresh()
                                        }
                                    }
                                }
                            }
                        }

                        Text {
                            visible: dreamcastPick.visible && dreamcastPick.choices.length <= 1
                            text: "No Dreamcast emulator set up yet. Add Flycast or RetroArch in "
                                  + "Settings, under Emulators."
                            color: ClassicTheme.textMuted
                            font.pixelSize: 14
                        }

                        // Philips CD-i: the same picker over openCDi and RetroArch's
                        // SAME CDi and CDi 2015 cores.
                        Flow {
                            id: cdiPick
                            width: Math.min(parent.width, 700)
                            spacing: 8
                            visible: detailsRoot.isCdiGame && pathBox.inLibrary

                            property int revision: 0
                            readonly property string chosen: {
                                cdiPick.revision
                                const g = detailsRoot.gameData
                                return (detailsRoot.api && g && g.source === "CD-i")
                                    ? detailsRoot.api.gameCdiEmulator(g.installDir || "") : ""
                            }

                            function refresh() { cdiPick.revision++ }

                            Connections {
                                target: detailsRoot.api
                                function onCdiEmulatorsChanged() { cdiPick.refresh() }
                            }

                            readonly property var choices: {
                                const list = detailsRoot.api ? detailsRoot.api.cdiEmulators : []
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
                                model: cdiPick.choices
                                delegate: Rectangle {
                                    id: cdiChip
                                    required property var modelData
                                    readonly property bool selected: cdiPick.chosen === cdiChip.modelData.id
                                    width: cdiChipText.implicitWidth + 32
                                    height: 34; radius: 17
                                    color: cdiChip.selected ? ClassicTheme.accent
                                         : (cdiChipArea.containsMouse ? ClassicTheme.bgEmphasis : ClassicTheme.bgRaised)
                                    border.color: cdiChip.selected ? ClassicTheme.focusRing : ClassicTheme.borderControl
                                    Behavior on color { ColorAnimation { duration: 150 } }

                                    Text {
                                        id: cdiChipText
                                        anchors.centerIn: parent
                                        text: cdiChip.modelData.label
                                        font.pixelSize: 13
                                        color: cdiChip.selected ? ClassicTheme.textInverse : ClassicTheme.textSecondary
                                    }
                                    MouseArea {
                                        id: cdiChipArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (!detailsRoot.api) return
                                            detailsRoot.api.setGameCdiEmulator(pathBox.installDir,
                                                                               cdiChip.modelData.id)
                                            cdiPick.refresh()
                                        }
                                    }
                                }
                            }
                        }

                        Text {
                            visible: cdiPick.visible && cdiPick.choices.length <= 1
                            text: "No CD-i emulator set up yet. Add openCDi or RetroArch in "
                                  + "Settings, under Emulators."
                            color: ClassicTheme.textMuted
                            font.pixelSize: 14
                        }

                        // Game Boy, GBC and GBA: the same picker over mGBA, SameBoy, Mesen
                        // and RetroArch's Game Boy cores -- only the ones that play this
                        // ROM's model, so never SameBoy for a GBA game.
                        Flow {
                            id: gbPick
                            width: Math.min(parent.width, 700)
                            spacing: 8
                            visible: detailsRoot.isGameBoyGame && pathBox.inLibrary

                            property int revision: 0
                            readonly property bool gba: !!detailsRoot.gameData && detailsRoot.gameData.source === "GBA"
                            readonly property string chosen: {
                                gbPick.revision
                                const g = detailsRoot.gameData
                                return (detailsRoot.api && detailsRoot.isGameBoyGame)
                                    ? detailsRoot.api.gameGbEmulator(g.installDir || "") : ""
                            }

                            function refresh() { gbPick.revision++ }

                            Connections {
                                target: detailsRoot.api
                                function onGbEmulatorsChanged() { gbPick.refresh() }
                            }

                            readonly property var choices: {
                                gbPick.revision
                                const g = detailsRoot.gameData
                                const list = (detailsRoot.api && detailsRoot.isGameBoyGame)
                                    ? detailsRoot.api.gbEmulatorsFor(g.installDir || "") : []
                                const named = function (e) { return e.brand + (e.version ? " " + e.version : "") }
                                let fallback = ""
                                for (let i = 0; i < list.length; ++i)
                                    if (gbPick.gba ? list[i].isDefaultGba : list[i].isDefaultGb) fallback = named(list[i])
                                const out = [{ id: "", label: fallback !== "" ? "Default (" + fallback + ")" : "Default" }]
                                for (let i = 0; i < list.length; ++i)
                                    out.push({ id: list[i].id, label: named(list[i]) })
                                return out
                            }

                            Repeater {
                                model: gbPick.choices
                                delegate: Rectangle {
                                    id: gbChip
                                    required property var modelData
                                    readonly property bool selected: gbPick.chosen === gbChip.modelData.id
                                    width: gbChipText.implicitWidth + 32
                                    height: 34; radius: 17
                                    color: gbChip.selected ? ClassicTheme.accent
                                         : (gbChipArea.containsMouse ? ClassicTheme.bgEmphasis : ClassicTheme.bgRaised)
                                    border.color: gbChip.selected ? ClassicTheme.focusRing : ClassicTheme.borderControl
                                    Behavior on color { ColorAnimation { duration: 150 } }

                                    Text {
                                        id: gbChipText
                                        anchors.centerIn: parent
                                        text: gbChip.modelData.label
                                        font.pixelSize: 13
                                        color: gbChip.selected ? ClassicTheme.textInverse : ClassicTheme.textSecondary
                                    }
                                    MouseArea {
                                        id: gbChipArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (!detailsRoot.api) return
                                            detailsRoot.api.setGameGbEmulator(pathBox.installDir,
                                                                             gbChip.modelData.id)
                                            gbPick.refresh()
                                        }
                                    }
                                }
                            }
                        }

                        Text {
                            visible: gbPick.visible && gbPick.choices.length <= 1
                            text: gbPick.gba
                                  ? "No GBA emulator set up yet. Add mGBA, Mesen or RetroArch (mGBA core) in "
                                    + "Settings, under Emulators."
                                  : "No Game Boy emulator set up yet. Add mGBA, SameBoy, Mesen or RetroArch in "
                                    + "Settings, under Emulators."
                            color: ClassicTheme.textMuted
                            font.pixelSize: 14
                        }

                        // PS2: the same picker over PCSX2 and RetroArch's PS2 core.
                        Flow {
                            id: ps2Pick
                            width: Math.min(parent.width, 700)
                            spacing: 8
                            visible: detailsRoot.isPs2Game && pathBox.inLibrary

                            property int revision: 0
                            readonly property string chosen: {
                                ps2Pick.revision
                                const g = detailsRoot.gameData
                                return (detailsRoot.api && g && g.source === "PS2")
                                    ? detailsRoot.api.gamePs2Emulator(g.installDir || "") : ""
                            }

                            function refresh() { ps2Pick.revision++ }

                            Connections {
                                target: detailsRoot.api
                                function onPs2EmulatorsChanged() { ps2Pick.refresh() }
                            }

                            readonly property var choices: {
                                const list = detailsRoot.api ? detailsRoot.api.ps2Emulators : []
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
                                model: ps2Pick.choices
                                delegate: Rectangle {
                                    id: ps2Chip
                                    required property var modelData
                                    readonly property bool selected: ps2Pick.chosen === ps2Chip.modelData.id
                                    width: ps2ChipText.implicitWidth + 32
                                    height: 34; radius: 17
                                    color: ps2Chip.selected ? ClassicTheme.accent
                                         : (ps2ChipArea.containsMouse ? ClassicTheme.bgEmphasis : ClassicTheme.bgRaised)
                                    border.color: ps2Chip.selected ? ClassicTheme.focusRing : ClassicTheme.borderControl
                                    Behavior on color { ColorAnimation { duration: 150 } }

                                    Text {
                                        id: ps2ChipText
                                        anchors.centerIn: parent
                                        text: ps2Chip.modelData.label
                                        font.pixelSize: 13
                                        color: ps2Chip.selected ? ClassicTheme.textInverse : ClassicTheme.textSecondary
                                    }
                                    MouseArea {
                                        id: ps2ChipArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (!detailsRoot.api) return
                                            detailsRoot.api.setGamePs2Emulator(pathBox.installDir,
                                                                              ps2Chip.modelData.id)
                                            ps2Pick.refresh()
                                        }
                                    }
                                }
                            }
                        }

                        Text {
                            visible: ps2Pick.visible && ps2Pick.choices.length <= 1
                            text: "No PS2 emulator set up yet. Add PCSX2 or RetroArch in "
                                  + "Settings, under Emulators."
                            color: ClassicTheme.textMuted
                            font.pixelSize: 14
                        }

                        // GameCube: the same picker over Dolphin and RetroArch's Dolphin core.
                        Flow {
                            id: gcPick
                            width: Math.min(parent.width, 700)
                            spacing: 8
                            visible: detailsRoot.isGameCubeGame && pathBox.inLibrary

                            property int revision: 0
                            readonly property string chosen: {
                                gcPick.revision
                                const g = detailsRoot.gameData
                                return (detailsRoot.api && g && g.source === "GameCube")
                                    ? detailsRoot.api.gameGcEmulator(g.installDir || "") : ""
                            }

                            function refresh() { gcPick.revision++ }

                            Connections {
                                target: detailsRoot.api
                                function onGcEmulatorsChanged() { gcPick.refresh() }
                            }

                            readonly property var choices: {
                                const list = detailsRoot.api ? detailsRoot.api.gcEmulators : []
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
                                model: gcPick.choices
                                delegate: Rectangle {
                                    id: gcChip
                                    required property var modelData
                                    readonly property bool selected: gcPick.chosen === gcChip.modelData.id
                                    width: gcChipText.implicitWidth + 32
                                    height: 34; radius: 17
                                    color: gcChip.selected ? ClassicTheme.accent
                                         : (gcChipArea.containsMouse ? ClassicTheme.bgEmphasis : ClassicTheme.bgRaised)
                                    border.color: gcChip.selected ? ClassicTheme.focusRing : ClassicTheme.borderControl
                                    Behavior on color { ColorAnimation { duration: 150 } }

                                    Text {
                                        id: gcChipText
                                        anchors.centerIn: parent
                                        text: gcChip.modelData.label
                                        font.pixelSize: 13
                                        color: gcChip.selected ? ClassicTheme.textInverse : ClassicTheme.textSecondary
                                    }
                                    MouseArea {
                                        id: gcChipArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (!detailsRoot.api) return
                                            detailsRoot.api.setGameGcEmulator(pathBox.installDir,
                                                                              gcChip.modelData.id)
                                            gcPick.refresh()
                                        }
                                    }
                                }
                            }
                        }

                        Text {
                            visible: gcPick.visible && gcPick.choices.length <= 1
                            text: "No GameCube emulator set up yet. Add Dolphin or RetroArch in "
                                  + "Settings, under Emulators."
                            color: ClassicTheme.textMuted
                            font.pixelSize: 14
                        }

                        // Wii: Dolphin only, so nothing to pick -- just say when
                        // there is none.
                        Text {
                            id: wiiHint
                            visible: detailsRoot.isWiiGame && pathBox.inLibrary
                                     && (!detailsRoot.api || detailsRoot.api.wiiEmulators.length === 0)
                            text: "No Wii emulator set up yet. Add Dolphin in Settings, under Emulators."
                            color: ClassicTheme.textMuted
                            font.pixelSize: 14
                        }

                        // Wii U: Cemu only, the same way.
                        Text {
                            id: wiiuHint
                            visible: detailsRoot.isWiiUGame && pathBox.inLibrary
                                     && (!detailsRoot.api || detailsRoot.api.wiiuEmulators.length === 0)
                            text: "No Wii U emulator set up yet. Add Cemu in Settings, under Emulators."
                            color: ClassicTheme.textMuted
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
                            ClassicAboutSection {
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
                            ClassicFactsSection {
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
                            ClassicReviewsSection {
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

        // ── Change the logo ─────────────────────────────────────────────────
        // On the top right corner of the logo as painted, and scrolling with
        // it. Outside the hero, whose art its glass captures.
        Loader {
            id: logoSwap
            parent: body.contentItem
            readonly property rect logo: heroBanner.logoRect
            readonly property bool onLogo: logoSwap.logo.width > 0
            width: 44; height: 44
            x: Math.round(logoSwap.logo.x + logoSwap.logo.width
                          - (logoSwap.onLogo ? logoSwap.width - 6 : logoSwap.width / 2))
            y: Math.round(Math.max(8, logoSwap.logo.y
                                      - (logoSwap.onLogo ? logoSwap.height - 8 : logoSwap.height / 2)))
            active: detailsRoot.artEditing
            sourceComponent: ArtSwapButton {
                api: detailsRoot.api
                installDir: detailsRoot.gameData ? (detailsRoot.gameData.installDir || "") : ""
                slot: "logo"
                backdrop: heroBanner
                backdropAt: Qt.point(logoSwap.x, logoSwap.y)
                mouseInControl: detailsRoot.mouseInControl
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
            color: ClassicTheme.bgPanel
            radius: 20

            Behavior on y { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
            Behavior on opacity { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }

            // The banner, tinted, behind the title.
            BannerGlass {
                tintColor: ClassicTheme.bgPanel
                source: heroBanner.glassSource
                radius: stickyHeader.radius
            }

            // Keeps clicks off the content underneath. Outside the Flickable,
            // so the wheel is passed on by hand.
            MouseArea {
                anchors.fill: parent
                onWheel: (wheel) => bodyWheel.take(wheel)
            }

            ClassicStickyTitle {
                anchors { fill: parent; leftMargin: 40; rightMargin: 40 + 44 + 20 }
                name: detailsRoot.gameData ? detailsRoot.gameData.name : ""
                logoSource: heroBanner.shownLogo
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
            border.color: closeButton.emphasized ? ClassicTheme.focusRing : ClassicTheme.borderControl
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

        // CHANGE HERO — beside CLOSE, and like it stays put while the page
        // scrolls under it.
        Loader {
            id: heroSwap
            anchors { top: closeButton.top; right: closeButton.left; rightMargin: 10 }
            width: closeButton.width; height: closeButton.height
            active: detailsRoot.artEditing
            sourceComponent: ArtSwapButton {
                api: detailsRoot.api
                installDir: detailsRoot.gameData ? (detailsRoot.gameData.installDir || "") : ""
                slot: "hero"
                backdrop: heroBanner
                backdropAt: Qt.point(heroSwap.x, heroSwap.y + body.contentY)
                mouseInControl: detailsRoot.mouseInControl
            }
        }

        // Takes every ALT + click on the page ahead of whatever is under it,
        // so none reaches PLAY or CLOSE. A press without ALT is turned down
        // and lands where it always did.
        MouseArea {
            anchors.fill: parent
            enabled: detailsRoot.canEditArt
            onPressed: (mouse) => { mouse.accepted = (mouse.modifiers & Qt.AltModifier) !== 0 }
            onClicked: detailsRoot.enterArtEditing()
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
            api: detailsRoot.api
            pageVisible: detailsRoot.visible
        }
    }
}
