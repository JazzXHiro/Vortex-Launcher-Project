pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Vortex

// The settings page. The left column lists setting sections; the right
// pane shows the active one. New sections go in the `sections` list and get
// their own page, in the same order, in the StackLayout below.
Popup {
    id: settingsRoot

    property var api: vortexApi
    // Updates to Vortex itself (ui/update_manager.cpp); null leaves them out.
    property var updates: null
    readonly property var sections: ["General", "UI", "Appearances", "Directories", "Emulators", "Removed games", "AI blocked games", "Recommendations", "Connections"]
    property string activeSection: "General"
    property string statusMessage: ""
    // The Emulators page's own line. Kept through the open that PLAY on a
    // Switch game with no emulator makes, so it can say why the page is up.
    property string switchStatus: ""
    property bool keepSwitchStatus: false

    // Opens Emulators on a platform (an id in emuPlatforms, or "" for the one
    // last shown) with text on its status line, which stays through the open.
    // main.qml calls it when PLAY needs an emulator set up.
    function showEmulatorStatus(platform, text) {
        settingsRoot.selectPlatform(platform);
        settingsRoot.switchStatus = text;
        settingsRoot.keepSwitchStatus = !settingsRoot.visible;
        settingsRoot.openConsole(settingsRoot.emuPlatform);
        if (!settingsRoot.visible)
            settingsRoot.open();
        settingsRoot.padReset();
        settingsRoot.statusWanted = true;
        Qt.callLater(settingsRoot.showStatusLine);
    }
    // The status line is at the end of the page, which may still be getting
    // its height, so the page stays at its end until it is steered.
    property bool statusWanted: false
    function showStatusLine() {
        if (settingsRoot.statusWanted)
            emulatorsPage.contentY = Math.max(0, emulatorsPage.contentHeight - emulatorsPage.height);
    }

    // ── Emulators: the consoles, and one's page ─────────────────────────────
    // The section shows the list of consoles; picking one opens its page over
    // the list, and All consoles (or Back) returns to it. `list` is the bridge
    // property its emulators are in.
    readonly property var emuPlatforms: [
        { id: "switch",     name: "Nintendo Switch",             list: "switchEmulators" },
        { id: "3ds",        name: "Nintendo 3DS",                list: "n3dsEmulators" },
        { id: "ds",         name: "Nintendo DS",                 list: "dsEmulators" },
        { id: "n64",        name: "Nintendo 64",                 list: "n64Emulators" },
        { id: "nes",        name: "NES / Famicom",               list: "nesEmulators" },
        { id: "snes",       name: "SNES / Super Famicom",        list: "snesEmulators" },
        { id: "a2600",      name: "Atari 2600",                  list: "a2600Emulators" },
        { id: "a5200",      name: "Atari 5200",                  list: "a5200Emulators" },
        { id: "a7800",      name: "Atari 7800",                  list: "a7800Emulators" },
        { id: "jaguar",     name: "Atari Jaguar",                list: "jaguarEmulators" },
        { id: "genesis",    name: "Genesis / 32X / CD",          list: "genesisEmulators" },
        { id: "saturn",     name: "Sega Saturn",                 list: "saturnEmulators" },
        { id: "dreamcast",  name: "Sega Dreamcast",              list: "dreamcastEmulators" },
        { id: "cdi",        name: "Philips CD-i",                list: "cdiEmulators" },
        { id: "gb",         name: "Game Boy / Color / Advance",  list: "gbEmulators" },
        { id: "ps1",        name: "PlayStation",                 list: "ps1Emulators" },
        { id: "psp",        name: "PlayStation Portable",        list: "pspEmulators" },
        { id: "ps2",        name: "PlayStation 2",               list: "ps2Emulators" },
        { id: "gc",         name: "GameCube",                    list: "gcEmulators" },
        { id: "wii",        name: "Wii",                         list: "wiiEmulators" },
        { id: "wiiu",       name: "Wii U",                       list: "wiiuEmulators" },
        { id: "xbox",       name: "Original Xbox",               list: "xboxEmulators" },
        { id: "x360",       name: "Xbox 360",                    list: "xbox360Emulators" },
        { id: "ps3",        name: "PlayStation 3",               list: "ps3Emulators" },
        { id: "ps4",        name: "PlayStation 4",               list: "ps4Emulators" },
        { id: "vita",       name: "PS Vita",                     list: "vitaEmulators" }
    ]
    property string emuPlatform: "switch"
    readonly property int emuPlatformIndex: {
        for (let i = 0; i < settingsRoot.emuPlatforms.length; ++i)
            if (settingsRoot.emuPlatforms[i].id === settingsRoot.emuPlatform) return i
        return 0
    }

    // What the list says beside a console: the emulator its games start in.
    function setUpText(emulators) {
        if (!emulators.length)
            return "Not set up"
        let first = emulators[0]
        for (let i = 0; i < emulators.length; ++i)
            if (emulators[i].isDefault === true)
                first = emulators[i]
        return first.brand + (emulators.length > 1 ? " + " + (emulators.length - 1) + " more" : "")
    }

    // A console's page is open over the list.
    property bool consoleOpen: false

    function openConsole(id) {
        settingsRoot.commitSlide()
        settingsRoot.selectPlatform(id)
        settingsRoot.activeSection = "Emulators"
        settingsRoot.consoleOpen = true
        settingsRoot.padItem = null
        emulatorsPage.contentY = 0
        if (settingsRoot.padLevel === "platforms")
            settingsRoot.padEnterPage()
    }
    function closeConsole() {
        if (!settingsRoot.consoleOpen)
            return
        settingsRoot.consoleOpen = false
        settingsRoot.padItem = null
        if (settingsRoot.padLevel === "page")
            settingsRoot.padLevel = "platforms"
        platformList.positionViewAtIndex(settingsRoot.emuPlatformIndex, ListView.Contain)
    }

    // A section picked in the sidebar. Emulators picked again closes the
    // console that is open.
    function showSection(name) {
        settingsRoot.commitSlide()
        settingsRoot.armedIndex = -1
        settingsRoot.consoleOpen = false
        settingsRoot.activeSection = name
    }

    function selectPlatform(id) {
        if (id === "" || id === settingsRoot.emuPlatform)
            return
        settingsRoot.emuPlatform = id
        settingsRoot.padItem = null
        settingsRoot.statusWanted = false
        emulatorsPage.contentY = 0
        platformList.positionViewAtIndex(settingsRoot.emuPlatformIndex, ListView.Contain)
    }

    // The card size the slider on the UI page is showing while it is held, or
    // -1. main.qml sizes the cards from this during the drag, and only the
    // release is handed to the bridge and written to settings.json.
    property real cardScalePreview: -1
    // What Reset puts it back to: m_cardScale's own start in vortex_bridge.h.
    readonly property real defaultCardScale: 0.85

    // While that slider is held the whole panel drops to translucent white
    // outlines -- no fills, no text -- so the cards resizing behind it stay in
    // view. Only the UI page can be showing then, so only it and the frame
    // around it need a ghost look. The pad's right stick moving it counts as
    // holding it, until the value has been saved.
    readonly property bool ghosted: cardSizeSlider.pressed || settingsRoot.padSliding

    // ── Controller ──────────────────────────────────────────────────────────
    // main.qml hands the pad's input to the pad* functions below while the
    // panel is up. Two levels: the section list on the left (up/down picks a
    // section, A or right goes into it) and the page itself (B comes back).
    // Emulators has a third between them, its list of consoles ("platforms").
    //
    // On a page the stops are found rather than listed: every control that
    // declares `padTarget` is one, and up/down/left/right move to the nearest
    // stop that way on screen, so a new switch needs nothing but the tag.
    // A stop's padActivate() is what A does; padStep(direction), when it has
    // one, takes left/right first; padFrame is the item the ring goes round.
    // Directories and Removed games are lists instead, walked row by row.
    property var pad: controller
    readonly property bool padInControl: settingsRoot.pad ? settingsRoot.pad.padInControl : false
    readonly property bool padShowing: settingsRoot.padInControl && settingsRoot.visible
    property string padLevel: "sidebar"
    property Item padItem: null
    property int padRow: 0
    // On an armed directory row: 0 is REMOVE, 1 CANCEL. Starts on CANCEL so
    // a stray press deletes nothing.
    property int padArmedChoice: 1
    // The right stick is moving the card size slider; saved once it rests.
    property bool padSliding: false

    // For main.qml's controller hint bar.
    // On the AI blocked games' list, which walks its own rows.
    readonly property bool aiListOpen:
        settingsRoot.activeSection === "AI blocked games" && settingsRoot.padLevel === "page"
    readonly property string aiListSection: aiBlockedPage.activeSection
    readonly property bool padArmed: settingsRoot.armedIndex >= 0

    readonly property bool padOnList:
        settingsRoot.activeSection === "Directories" || settingsRoot.activeSection === "Removed games"

    function padReset() {
        // A console's page opened for the user (showEmulatorStatus) is where
        // the pad starts, too.
        settingsRoot.padLevel = settingsRoot.consoleOpen ? "page" : "sidebar"
        settingsRoot.padItem = null
        settingsRoot.padRow = 0
        settingsRoot.padArmedChoice = 1
    }

    onActiveSectionChanged: {
        settingsRoot.padItem = null
        settingsRoot.padRow = 0
        settingsRoot.updateRing()
    }
    onPadItemChanged: settingsRoot.updateRing()
    onPadRowChanged: settingsRoot.updateRing()
    onPadLevelChanged: settingsRoot.updateRing()

    function flipSwitch(sw) {
        sw.toggle()
        sw.toggled()   // what a click emits, so the switch's own handler saves it
    }

    function pageRoot() {
        switch (settingsRoot.activeSection) {
        case "General":         return generalPage
        case "UI":              return uiPage
        case "Appearances":     return appearancesPage
        case "Emulators":       return emulatorsPage
        case "Recommendations": return recsPage
        case "Connections":     return connectionsPage
        }
        return null
    }

    function collectTargets(item, out) {
        if (!item || !item.visible)
            return
        if (item.padTarget === true && item.enabled)
            out.push(item)
        const kids = item.children
        for (let i = 0; i < kids.length; ++i)
            settingsRoot.collectTargets(kids[i], out)
    }

    function padTargets() {
        const out = []
        settingsRoot.collectTargets(settingsRoot.pageRoot(), out)
        return out
    }

    function frameOf(item) {
        return item && item.padFrame ? item.padFrame : item
    }

    // Where a stop sits, in one shared frame, so stops anywhere on the page
    // can be compared.
    function rectOf(item) {
        const f = settingsRoot.frameOf(item)
        return f.mapToItem(rightPane, 0, 0, f.width, f.height)
    }

    // Top-left-most: where a page is entered.
    function firstTarget(targets) {
        let best = null, bestRect = null
        for (let i = 0; i < targets.length; ++i) {
            const r = settingsRoot.rectOf(targets[i])
            if (!best || r.y < bestRect.y - 1 || (Math.abs(r.y - bestRect.y) <= 1 && r.x < bestRect.x)) {
                best = targets[i]
                bestRect = r
            }
        }
        return best
    }

    // The nearest stop in a direction: up/down pick the closest row first and
    // then the closest column in it, which walks a grid of checkboxes the way
    // it looks; left/right stay on the stop's own row. Null when there is none.
    function neighbour(direction, targets) {
        const cur = settingsRoot.rectOf(settingsRoot.padItem)
        const cx = cur.x + cur.width / 2
        let best = null, bestScore = Infinity
        for (let i = 0; i < targets.length; ++i) {
            const t = targets[i]
            if (t === settingsRoot.padItem)
                continue
            const r = settingsRoot.rectOf(t)
            const dx = Math.abs(r.x + r.width / 2 - cx)
            let score
            if (direction === "down") {
                if (r.y <= cur.y + 1) continue
                score = (r.y - cur.y) * 1000 + dx
            } else if (direction === "up") {
                if (r.y >= cur.y - 1) continue
                score = (cur.y - r.y) * 1000 + dx
            } else {
                const sameRow = r.y < cur.y + cur.height && r.y + r.height > cur.y
                const side = r.x + r.width / 2 - cx
                if (!sameRow || (direction === "left" ? side >= 0 : side <= 0)) continue
                score = dx
            }
            if (score < bestScore) {
                bestScore = score
                best = t
            }
        }
        return best
    }

    // The open page when it is one of the scrolling ones, else null.
    function scrollPage() {
        const page = settingsRoot.pageRoot()
        return page === generalPage || page === recsPage || page === emulatorsPage ? page : null
    }

    // Keeps the selection inside the scrolling General, Recommendations and
    // Emulators pages.
    function revealTarget(item) {
        const page = settingsRoot.scrollPage()
        if (!item || !page)
            return
        const f = settingsRoot.frameOf(item)
        const top = f.mapToItem(page.contentItem, 0, 0).y
        const limit = Math.max(0, page.contentHeight - page.height)
        if (top - 12 < page.contentY)
            page.contentY = top < 140 ? 0 : top - 12
        else if (top + f.height + 12 > page.contentY + page.height)
            page.contentY = Math.min(limit, top + f.height + 12 - page.height)
    }

    function padFocus(item) {
        settingsRoot.padItem = item
        settingsRoot.statusWanted = false
        settingsRoot.revealTarget(item)
        settingsRoot.updateRing()
    }

    // ── The two list pages ──────────────────────────────────────────────────
    function padList() {
        return settingsRoot.activeSection === "Directories" ? dirList : removedList
    }
    // Rows, plus ADD DIRECTORY as the last stop on Directories.
    function padListStops() {
        return settingsRoot.padList().count + (settingsRoot.activeSection === "Directories" ? 1 : 0)
    }

    function padListMove(direction) {
        const list = settingsRoot.padList()
        const armed = settingsRoot.activeSection === "Directories"
                      && settingsRoot.armedIndex >= 0 && settingsRoot.armedIndex === settingsRoot.padRow
        if (armed && (direction === "left" || direction === "right")) {
            settingsRoot.padArmedChoice = settingsRoot.padArmedChoice === 0 ? 1 : 0
            return
        }
        if (direction === "left") {
            settingsRoot.padLevel = "sidebar"
            return
        }
        if (direction === "right")
            return
        const stops = settingsRoot.padListStops()
        if (stops === 0)
            return
        const next = Math.max(0, Math.min(stops - 1, settingsRoot.padRow + (direction === "down" ? 1 : -1)))
        if (next === settingsRoot.padRow)
            return
        settingsRoot.armedIndex = -1
        settingsRoot.padRow = next
        if (next < list.count)
            list.positionViewAtIndex(next, ListView.Contain)
    }

    function padListAccept() {
        const list = settingsRoot.padList()
        const row = settingsRoot.padRow
        if (settingsRoot.activeSection === "Directories") {
            if (row >= list.count) {
                settingsRoot.requestAddDirectory()
                return
            }
            // A is the row's ✕: it arms the row, and only a second A on
            // REMOVE takes the folder out.
            if (settingsRoot.armedIndex !== row) {
                settingsRoot.armedIndex = row
                settingsRoot.padArmedChoice = 1
                return
            }
            if (settingsRoot.padArmedChoice === 0)
                settingsRoot.removeDirectory(settingsRoot.api.localDirectories[row])
            else
                settingsRoot.armedIndex = -1
            return
        }
        // Removed games: A is the row's RESTORE.
        if (row < list.count && settingsRoot.api)
            settingsRoot.restoreGame(settingsRoot.api.removedGames[row])
    }

    function removeDirectory(folder) {
        settingsRoot.armedIndex = -1;
        settingsRoot.statusMessage = "Removing folder and cleaning up artwork…";
        if (settingsRoot.api)
            settingsRoot.api.removeLocalGameDirectory(folder);
    }

    function restoreGame(record) {
        if (!settingsRoot.api || !record) return;
        // Restoring rescans the disk, so reuse the wait the add-directory
        // button already reports with.
        settingsRoot.awaitingScan = true;
        settingsRoot.statusMessage = "Restoring " + record.name + " — rescanning library…";
        settingsRoot.api.restoreToLibrary(record.name);
    }

    function bulkPlatforms(all) {
        if (!settingsRoot.api) return;
        if (!all) {
            settingsRoot.api.setEnabledPlatforms([]);
            return;
        }
        const ids = [];
        const groups = settingsRoot.api.platformGroups;
        for (let g = 0; g < groups.length; ++g)
            for (let e = 0; e < groups[g].entries.length; ++e)
                ids.push(groups[g].entries[e].id);
        settingsRoot.api.setEnabledPlatforms(ids);
    }

    // ── The platform list ───────────────────────────────────────────────────
    function padPlatformMove(direction) {
        const at = settingsRoot.emuPlatformIndex
        if (direction === "right") {
            settingsRoot.openConsole(settingsRoot.emuPlatform)
        } else if (direction === "left") {
            settingsRoot.padLevel = "sidebar"
        } else {
            const next = Math.max(0, Math.min(settingsRoot.emuPlatforms.length - 1,
                                              at + (direction === "down" ? 1 : -1)))
            settingsRoot.selectPlatform(settingsRoot.emuPlatforms[next].id)
        }
    }

    // Where a page goes back to.
    function padLeavePage() {
        if (settingsRoot.consoleOpen)
            settingsRoot.closeConsole()
        else
            settingsRoot.padLevel = "sidebar"
    }

    // ── Entry points from main.qml ──────────────────────────────────────────
    function padEnterPage() {
        if (settingsRoot.activeSection === "AI blocked games") {
            settingsRoot.padLevel = "page"
            return
        }
        if (settingsRoot.activeSection === "Emulators" && !settingsRoot.consoleOpen) {
            settingsRoot.padLevel = "platforms"
            return
        }
        if (settingsRoot.padOnList) {
            settingsRoot.padLevel = "page"
            settingsRoot.padRow = Math.max(0, Math.min(settingsRoot.padRow, settingsRoot.padListStops() - 1))
            return
        }
        const first = settingsRoot.firstTarget(settingsRoot.padTargets())
        if (!first)
            return
        settingsRoot.padLevel = "page"
        settingsRoot.padFocus(first)
    }

    function padNavigate(direction) {
        if (settingsRoot.aiListOpen) {
            if (!aiBlockedPage.padNavigate(direction))
                settingsRoot.padLevel = "sidebar"
            return
        }
        if (settingsRoot.padLevel === "sidebar") {
            if (direction === "right") {
                settingsRoot.padEnterPage()
                return
            }
            if (direction !== "up" && direction !== "down")
                return
            const at = settingsRoot.sections.indexOf(settingsRoot.activeSection)
            const next = Math.max(0, Math.min(settingsRoot.sections.length - 1,
                                              at + (direction === "down" ? 1 : -1)))
            settingsRoot.showSection(settingsRoot.sections[next])
            return
        }
        if (settingsRoot.padLevel === "platforms") {
            settingsRoot.padPlatformMove(direction)
            return
        }

        if (settingsRoot.padOnList) {
            settingsRoot.padListMove(direction)
            return
        }

        const targets = settingsRoot.padTargets()
        if (!settingsRoot.padItem || targets.indexOf(settingsRoot.padItem) < 0) {
            settingsRoot.padFocus(settingsRoot.firstTarget(targets))
            return
        }
        if ((direction === "left" || direction === "right") && settingsRoot.padItem.padStep
            && settingsRoot.padItem.padStep(direction))
            return
        const next = settingsRoot.neighbour(direction, targets)
        if (next)
            settingsRoot.padFocus(next)
        else if (direction === "left")
            settingsRoot.padLeavePage()
    }

    function padAccept() {
        if (settingsRoot.aiListOpen) {
            aiBlockedPage.padAccept()
            return
        }
        if (settingsRoot.padLevel === "platforms") {
            settingsRoot.openConsole(settingsRoot.emuPlatform)
            return
        }
        if (settingsRoot.padLevel !== "page") {
            settingsRoot.padEnterPage()
            return
        }
        if (settingsRoot.padOnList) {
            settingsRoot.padListAccept()
            return
        }
        if (settingsRoot.padItem && settingsRoot.padItem.padActivate)
            settingsRoot.padItem.padActivate()
        else
            settingsRoot.padEnterPage()
    }

    // True when Back was used here; false lets main.qml close the panel.
    function padBack() {
        if (settingsRoot.aiListOpen && aiBlockedPage.padBack())
            return true
        if (settingsRoot.padLevel === "platforms") {
            settingsRoot.padLevel = "sidebar"
            return true
        }
        if (settingsRoot.padLevel !== "page")
            return false
        if (settingsRoot.armedIndex >= 0) {
            settingsRoot.armedIndex = -1
            return true
        }
        // Inside the platform list, B folds it back into its header.
        if (platformHeader.expanded && settingsRoot.padItem
            && (settingsRoot.padItem === platformHeader
                || settingsRoot.isInside(settingsRoot.padItem, platformBox))) {
            platformHeader.expanded = false
            settingsRoot.padFocus(platformHeader)
            return true
        }
        settingsRoot.padLeavePage()
        return true
    }

    function isInside(item, ancestor) {
        for (let p = item; p; p = p.parent)
            if (p === ancestor) return true
        return false
    }

    // X: on Directories, the ADD DIRECTORY shortcut.
    function padX() {
        if (settingsRoot.aiListOpen) {
            aiBlockedPage.padFocusSearch()
            return
        }
        if (settingsRoot.activeSection === "Directories")
            settingsRoot.requestAddDirectory()
    }

    // Right stick: left/right move the selected slider (or the page's only
    // one), up/down scroll the page when it is a scrolling one.
    function padAdjust(direction) {
        if (settingsRoot.aiListOpen)
            return
        if (direction === "left" || direction === "right") {
            const slider = settingsRoot.padItem && settingsRoot.padItem.padSlider
                           ? settingsRoot.padItem
                           : (settingsRoot.activeSection === "UI" ? cardSizeSlider : null)
            if (slider === cardSizeSlider)
                settingsRoot.slideCardSize(direction === "right" ? 0.01 : -0.01)
            return
        }
        const page = settingsRoot.scrollPage()
        if (page) {
            settingsRoot.statusWanted = false
            const limit = Math.max(0, page.contentHeight - page.height)
            page.contentY = Math.max(0, Math.min(limit, page.contentY + (direction === "down" ? 60 : -60)))
        }
    }

    function slideCardSize(step) {
        const v = Math.max(cardSizeSlider.from, Math.min(cardSizeSlider.to,
                           Math.round((cardSizeSlider.value + step) * 100) / 100))
        settingsRoot.padSliding = true
        cardSizeSlider.value = v
        settingsRoot.cardScalePreview = v
        slideCommit.restart()
    }

    // Saved once the stick has rested, as a release of the mouse would.
    Timer {
        id: slideCommit
        interval: 700
        onTriggered: settingsRoot.commitSlide()
    }
    function commitSlide() {
        slideCommit.stop()
        if (!settingsRoot.padSliding)
            return
        if (settingsRoot.api)
            settingsRoot.api.setCardScale(Math.round(cardSizeSlider.value * 100) / 100)
        settingsRoot.cardScalePreview = -1
        settingsRoot.padSliding = false
    }
    onClosed: {
        settingsRoot.commitSlide()
        // It opens again on the list.
        settingsRoot.statusWanted = false
        settingsRoot.consoleOpen = false
    }

    // ── The selection ring ──────────────────────────────────────────────────
    function currentFrame() {
        if (settingsRoot.padLevel !== "page")
            return null
        if (settingsRoot.padOnList) {
            const list = settingsRoot.padList()
            if (settingsRoot.padRow < list.count)
                return list.itemAtIndex(settingsRoot.padRow)
            return settingsRoot.activeSection === "Directories" ? addDirButton : null
        }
        return settingsRoot.padItem ? settingsRoot.frameOf(settingsRoot.padItem) : null
    }

    function updateRing() {
        const f = settingsRoot.currentFrame()
        if (!f || !f.visible || !settingsRoot.visible) {
            padRing.shown = false
            return
        }
        const r = f.mapToItem(rightPane, 0, 0, f.width, f.height)
        const m = 6
        padRing.x = r.x - m
        padRing.y = r.y - m
        padRing.width = r.width + 2 * m
        padRing.height = r.height + 2 * m
        padRing.shown = true
    }

    // Mood ids match scoring.MOOD_LABELS / MOOD_NAMES in analytics/scoring.py
    // and the start screen in main.qml. The names are user-visible in all of
    // them, since explain() writes "Fits your <name> mood" onto the cards, so
    // they must not drift apart.
    readonly property var moods: [
        { value: 3, label: "Neutral" },
        { value: 0, label: "Relaxed" },
        { value: 1, label: "Competitive" },
        { value: 2, label: "Immersive" }
    ]

    // Position of a mood id in `moods`. Falls back to 0 — Neutral, which is
    // also the bridge's default — rather than -1, so the picker always has
    // something to show.
    function moodIndex(id) {
        for (let i = 0; i < settingsRoot.moods.length; ++i) {
            if (settingsRoot.moods[i].value === id)
                return i;
        }
        return 0;
    }

    // The FolderDialog lives in main.qml so the top-bar shortcut and this panel
    // share one picker; main.qml calls reportAddResult() with the outcome.
    signal requestAddDirectory()

    // The Steam session lives in main.qml's SteamLogin, which this panel
    // cannot reach by id.
    signal requestSteamSignIn()
    signal requestSteamSignOut()
    // Likewise main.qml's EpicLogin.
    signal requestEpicSignIn()
    signal requestEpicSignOut()
    // "See what's new": main.qml has the prompt.
    signal updateRequested()

    // This panel renders in the overlay layer, above the full-screen loading
    // spinner, so it reports scan progress itself.
    property bool awaitingScan: false

    // Row index whose ✕ was clicked and is awaiting confirmation; -1 for none.
    property int armedIndex: -1

    function reportAddResult(added) {
        if (!added) {
            settingsRoot.statusMessage = "That folder is already in the list.";
            return;
        }
        settingsRoot.awaitingScan = true;
        settingsRoot.statusMessage = "Scanning folder and fetching artwork…";
    }

    Connections {
        target: settingsRoot.api

        function onLoadingChanged() {
            if (settingsRoot.awaitingScan && !settingsRoot.api.isLoading) {
                settingsRoot.awaitingScan = false;
                settingsRoot.statusMessage = "Library updated — artwork downloaded.";
            }
        }

        // Row indices shift when the list changes, so never leave one armed.
        function onLocalDirectoriesChanged() {
            settingsRoot.armedIndex = -1;
        }

        function onSwitchScanFinished(message) {
            settingsRoot.switchStatus = message;
        }

        // PLAY on an emulated game with no emulator (or one that cannot start)
        // is answered in main.qml, which builds this panel when it is not up
        // yet and calls showEmulatorStatus.

        function onDirectoryRemoved(folder, gamesRemoved, artworkDeleted) {
            settingsRoot.statusMessage =
                "Removed " + gamesRemoved + " game" + (gamesRemoved === 1 ? "" : "s") +
                " · deleted artwork for " + artworkDeleted + ".";
        }
    }

    // The room main.qml leaves the pages.
    property rect pageRect: Qt.rect(0, 0, parent ? parent.width : 0, parent ? parent.height : 0)
    x: settingsRoot.pageRect.x
    y: settingsRoot.pageRect.y
    width: settingsRoot.pageRect.width
    height: settingsRoot.pageRect.height
    modal: false; focus: true
    closePolicy: Popup.NoAutoClose
    padding: 0

    // One level back: a console's page, then its list. False when there was
    // none.
    function goBack() {
        if (!settingsRoot.consoleOpen)
            return false
        settingsRoot.closeConsole()
        return true
    }
    Shortcut {
        sequence: "Escape"
        enabled: settingsRoot.visible && !aiBlockedPage.searching
        onActivated: if (!settingsRoot.goBack()) settingsRoot.close()
    }

    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: 160; easing.type: Easing.OutCubic }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; to: 0.0; duration: 110; easing.type: Easing.InCubic }
    }

    onOpened: {
        settingsRoot.statusMessage = "";
        if (!settingsRoot.keepSwitchStatus)
            settingsRoot.switchStatus = "";
        settingsRoot.keepSwitchStatus = false;
        settingsRoot.awaitingScan = false;
        settingsRoot.armedIndex = -1;
        settingsRoot.padReset();
        if (settingsRoot.api) settingsRoot.api.refreshLocalDirectories();
    }

    background: Rectangle {
        color: settingsRoot.ghosted ? "transparent" : Theme.bgWindow
        Behavior on color { ColorAnimation { duration: 150 } }
    }

    contentItem: RowLayout {
        spacing: 0

        // ── LEFT COLUMN: section list ────────────────────────────────────────
        Item {
            id: sidebar
            Layout.preferredWidth: 230
            Layout.fillHeight: true

            Column {
                x: 16; y: 24
                width: parent.width - 32
                spacing: 2

                Repeater {
                    model: settingsRoot.sections
                    delegate: Rectangle {
                        id: sectionButton
                        required property string modelData

                        readonly property bool active: settingsRoot.activeSection === sectionButton.modelData
                        readonly property bool padFocused: sectionButton.active && settingsRoot.padShowing
                                                           && settingsRoot.padLevel === "sidebar"

                        width: parent.width; height: 44; radius: 6
                        color: settingsRoot.ghosted ? "transparent"
                             : sectionButton.active ? Theme.menuSelected
                             : sectionArea.containsMouse && !settingsRoot.padInControl ? Theme.hoverFill : "transparent"
                        border.width: sectionButton.padFocused ? 2 : (settingsRoot.ghosted ? 1 : 0)
                        border.color: sectionButton.padFocused ? Theme.focusRing
                                    : (sectionButton.active ? Theme.ghostLine : Theme.ghostLineFaint)
                        Accessible.role: Accessible.Button
                        Accessible.name: sectionButton.modelData
                        Accessible.onPressAction: settingsRoot.showSection(sectionButton.modelData)

                        Text {
                            x: 14
                            anchors.verticalCenter: parent.verticalCenter
                            text: sectionButton.modelData
                            color: Theme.textPrimary
                            font.pixelSize: 17; font.weight: Font.Bold
                            opacity: settingsRoot.ghosted ? 0 : 1
                            Behavior on opacity { NumberAnimation { duration: 150 } }
                        }
                        MouseArea {
                            id: sectionArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: settingsRoot.showSection(sectionButton.modelData)
                        }
                    }
                }

                // Set from project() in CMakeLists.txt via main_ui.cpp.
                Text {
                    leftPadding: 14
                    topPadding: 22
                    text: "Vortex " + Qt.application.version
                    color: Theme.textFaint; font.pixelSize: 14
                    opacity: settingsRoot.ghosted ? 0 : 1
                    Behavior on opacity { NumberAnimation { duration: 150 } }
                }
            }
        }

        // ── RIGHT PANE: active section ───────────────────────────────────────
        Item {
            id: rightPane
            Layout.fillWidth: true
            Layout.fillHeight: true

            // The pad's selection on the page. Out of the layouts (it would be
            // laid out as one more row otherwise), so it follows its stop by
            // position: on every move, and on a timer while the page is being
            // steered, which keeps up with scrolling and folding sections.
            Rectangle {
                id: padRing
                property bool shown: false
                z: 6
                visible: padRing.shown && settingsRoot.padShowing && settingsRoot.padLevel === "page"
                color: "transparent"
                radius: 10
                border.width: 2
                border.color: settingsRoot.ghosted ? Theme.ghostText : Theme.focusRing
                Behavior on x { NumberAnimation { duration: 110; easing.type: Easing.OutCubic } }
                Behavior on y { NumberAnimation { duration: 110; easing.type: Easing.OutCubic } }
                Behavior on width { NumberAnimation { duration: 110; easing.type: Easing.OutCubic } }
                Behavior on height { NumberAnimation { duration: 110; easing.type: Easing.OutCubic } }
            }
            Timer {
                interval: 50
                repeat: true
                running: settingsRoot.padShowing && settingsRoot.padLevel === "page"
                onTriggered: settingsRoot.updateRing()
            }

            ColumnLayout {
                anchors.fill: parent
                anchors.leftMargin: settingsRoot.pageInset
                spacing: 0

                // One page per entry in `sections`, in the same order.
                StackLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    // Its own minimum is the tallest page's, which on a short
                    // window is more than there is.
                    Layout.minimumHeight: 0
                    currentIndex: settingsRoot.sections.indexOf(settingsRoot.activeSection)

                    // ── PAGE: General ────────────────────────────────────────
                    // Scrolls like Emulators: taller than a small window.
                    Flickable {
                        id: generalPage
                        onContentYChanged: settingsRoot.updateRing()

                        clip: true
                        contentWidth: width
                        contentHeight: generalColumn.height + 68
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: VortexScrollBar { }

                        ColumnLayout {
                            id: generalColumn
                            y: 28
                            width: settingsRoot.pageWidth
                            spacing: 18

                            Heading {
                                Layout.topMargin: 0
                                text: "Trailers"
                            }

                            // Where a trailer's sound starts on the details page.
                            // The player's own mute button works either way.
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 14

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    // Its texts are held to a width that reads well; it is not.
                                    Layout.maximumWidth: Number.POSITIVE_INFINITY
                                    spacing: 3

                                    Text {
                                        text: "Start trailers muted"
                                        color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        Layout.maximumWidth: 620
                                        text: "Trailers on a game's page play with the sound off until you unmute them."
                                        color: Theme.textSecondary; font.pixelSize: 14
                                        wrapMode: Text.WordWrap
                                    }
                                }

                                Switch {
                                    id: trailersMutedSwitch
                                    // A pad stop; the ring goes round the whole row.
                                    readonly property bool padTarget: true
                                    readonly property Item padFrame: parent
                                    function padActivate() { settingsRoot.flipSwitch(trailersMutedSwitch) }

                                    HoverHandler { cursorShape: Qt.PointingHandCursor }

                                    Layout.alignment: Qt.AlignVCenter
                                    Layout.rightMargin: 8
                                    padding: 0
                                    implicitWidth: 46
                                    implicitHeight: 26

                                    Binding {
                                        target: trailersMutedSwitch
                                        property: "checked"
                                        value: settingsRoot.api ? settingsRoot.api.trailersStartMuted : false
                                    }

                                    onToggled: {
                                        if (settingsRoot.api)
                                            settingsRoot.api.setTrailersStartMuted(trailersMutedSwitch.checked);
                                    }

                                    indicator: SwitchTrack { on: trailersMutedSwitch.checked }

                                    contentItem: Item {}
                                }
                            }

                            Heading {
                                text: "Background"
                            }

                            // Closing the launcher hands over to VortexTray.exe, a
                            // few-MB process that watches the library and records
                            // sessions exactly as the launcher does.
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 14

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    // Its texts are held to a width that reads well; it is not.
                                    Layout.maximumWidth: Number.POSITIVE_INFINITY
                                    spacing: 3

                                    Text {
                                        text: "Keep tracking in the system tray"
                                        color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        Layout.maximumWidth: 620
                                        text: "When you close Vortex, a small tray app keeps recording playtime for "
                                              + "games you start from Steam, shortcuts or other launchers. "
                                              + "Click its icon to open Vortex again."
                                        color: Theme.textSecondary; font.pixelSize: 14
                                        wrapMode: Text.WordWrap
                                    }
                                }

                                Switch {
                                    id: runInTraySwitch
                                    // A pad stop; the ring goes round the whole row.
                                    readonly property bool padTarget: true
                                    readonly property Item padFrame: parent
                                    function padActivate() { settingsRoot.flipSwitch(runInTraySwitch) }

                                    HoverHandler { cursorShape: Qt.PointingHandCursor }

                                    Layout.alignment: Qt.AlignVCenter
                                    Layout.rightMargin: 8
                                    padding: 0
                                    implicitWidth: 46
                                    implicitHeight: 26

                                    Binding {
                                        target: runInTraySwitch
                                        property: "checked"
                                        value: settingsRoot.api ? settingsRoot.api.runInTray : false
                                    }

                                    onToggled: {
                                        if (settingsRoot.api)
                                            settingsRoot.api.setRunInTray(runInTraySwitch.checked);
                                    }

                                    indicator: SwitchTrack { on: runInTraySwitch.checked }

                                    contentItem: Item {}
                                }
                            }

                            RowRule { }

                            // Only does anything while the tray is on: it starts the
                            // tray at sign-in, so a reboot does not leave games
                            // untracked until Vortex has been opened once.
                            RowLayout {
                                id: startWithWindowsRow
                                readonly property bool available: settingsRoot.api ? settingsRoot.api.runInTray : false

                                Layout.fillWidth: true
                                spacing: 14
                                enabled: available
                                opacity: available ? 1 : 0.4
                                Behavior on opacity { NumberAnimation { duration: 150 } }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    // Its texts are held to a width that reads well; it is not.
                                    Layout.maximumWidth: Number.POSITIVE_INFINITY
                                    spacing: 3

                                    Text {
                                        text: "Start with Windows"
                                        color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        Layout.maximumWidth: 620
                                        text: startWithWindowsRow.available
                                              ? "Starts the tray app when you sign in, so games are tracked after a restart "
                                                + "without opening Vortex first."
                                              : "Turn on tray tracking first."
                                        color: Theme.textSecondary; font.pixelSize: 14
                                        wrapMode: Text.WordWrap
                                    }
                                }

                                Switch {
                                    id: startWithWindowsSwitch
                                    // A pad stop; the ring goes round the whole row.
                                    readonly property bool padTarget: true
                                    readonly property Item padFrame: parent
                                    function padActivate() { settingsRoot.flipSwitch(startWithWindowsSwitch) }

                                    HoverHandler { cursorShape: Qt.PointingHandCursor }

                                    Layout.alignment: Qt.AlignVCenter
                                    Layout.rightMargin: 8
                                    padding: 0
                                    implicitWidth: 46
                                    implicitHeight: 26

                                    Binding {
                                        target: startWithWindowsSwitch
                                        property: "checked"
                                        value: settingsRoot.api ? settingsRoot.api.startWithWindows : false
                                    }

                                    onToggled: {
                                        if (settingsRoot.api)
                                            settingsRoot.api.setStartWithWindows(startWithWindowsSwitch.checked);
                                    }

                                    indicator: SwitchTrack { on: startWithWindowsSwitch.checked }

                                    contentItem: Item {}
                                }
                            }

                            Heading {
                                text: "Updates"
                            }

                            // Vortex's own updates (ui/update_manager.cpp). Off, it
                            // never asks GitHub by itself; Check now still does.
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 14
                                enabled: settingsRoot.updates ? settingsRoot.updates.supported : false
                                opacity: enabled ? 1 : 0.4

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    Layout.maximumWidth: Number.POSITIVE_INFINITY
                                    spacing: 3

                                    Text {
                                        text: "Check for updates automatically"
                                        color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        Layout.maximumWidth: 620
                                        text: "Vortex tells you when a new version is out. Nothing is "
                                              + "downloaded or installed until you say so."
                                        color: Theme.textSecondary; font.pixelSize: 14
                                        wrapMode: Text.WordWrap
                                    }
                                }

                                Switch {
                                    id: checkUpdatesSwitch
                                    // A pad stop; the ring goes round the whole row.
                                    readonly property bool padTarget: true
                                    readonly property Item padFrame: parent
                                    function padActivate() { settingsRoot.flipSwitch(checkUpdatesSwitch) }

                                    HoverHandler { cursorShape: Qt.PointingHandCursor }

                                    Layout.alignment: Qt.AlignVCenter
                                    Layout.rightMargin: 8
                                    padding: 0
                                    implicitWidth: 46
                                    implicitHeight: 26

                                    Binding {
                                        target: checkUpdatesSwitch
                                        property: "checked"
                                        value: settingsRoot.updates ? settingsRoot.updates.autoCheck : false
                                    }

                                    onToggled: {
                                        if (settingsRoot.updates)
                                            settingsRoot.updates.autoCheck = checkUpdatesSwitch.checked;
                                    }

                                    indicator: SwitchTrack { on: checkUpdatesSwitch.checked }

                                    contentItem: Item {}
                                }
                            }

                            RowRule { }

                            RowLayout {
                                id: updateRow
                                Layout.fillWidth: true
                                spacing: 14

                                readonly property var updates: settingsRoot.updates
                                readonly property bool supported: !!updateRow.updates && updateRow.updates.supported
                                readonly property string phase: updateRow.updates ? updateRow.updates.phase : "idle"

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    Layout.maximumWidth: Number.POSITIVE_INFINITY
                                    spacing: 3

                                    Text {
                                        text: "Vortex " + Qt.application.version
                                        color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        Layout.maximumWidth: 620
                                        text: {
                                            const u = updateRow.updates
                                            if (!u) return ""
                                            if (!u.supported) return u.unsupportedReason
                                            switch (updateRow.phase) {
                                            case "checking":    return "Checking…"
                                            case "available":   return "Vortex " + u.version + " is available."
                                            case "downloading": return u.reconnecting
                                                ? "Connection lost. Trying again…"
                                                : "Downloading " + u.version + " — " + Math.floor(u.progress * 100) + "%"
                                            case "verifying":   return "Checking the download…"
                                            case "ready":       return u.installsOnClose
                                                ? "Vortex " + u.version + " installs when you close Vortex."
                                                : "Vortex " + u.version + " is ready to install."
                                            case "closing":     return "Closing to update…"
                                            case "failed":      return u.error
                                            }
                                            return u.checkResult !== "" ? u.checkResult
                                                                        : "See if there is a newer version."
                                        }
                                        color: updateRow.supported
                                               && (updateRow.phase === "failed"
                                                   || (updateRow.phase === "idle" && updateRow.updates.checkFailed))
                                               ? Theme.caution : Theme.textSecondary
                                        font.pixelSize: 14
                                        wrapMode: Text.WordWrap
                                    }
                                }

                                PillButton {
                                    id: updateQuietButton
                                    readonly property bool padTarget: true
                                    function padActivate() {
                                        if (updateRow.phase === "ready") updateRow.updates.discard()
                                        else updateRow.updates.cancel()
                                    }
                                    Layout.alignment: Qt.AlignVCenter
                                    visible: updateRow.phase === "ready" || updateRow.phase === "downloading"
                                    cornerRadius: Theme.hoverRadius
                                    text: updateRow.phase === "ready" ? "Don't install" : "Cancel"
                                    onClicked: padActivate()
                                }
                                PillButton {
                                    id: updateButton
                                    readonly property bool padTarget: true
                                    function padActivate() {
                                        if (updateButton.busy) return
                                        switch (updateRow.phase) {
                                        case "available": settingsRoot.updateRequested(); break
                                        case "ready":     updateRow.updates.restartNow(); break
                                        case "failed":    updateRow.updates.retry(); break
                                        default:          updateRow.updates.check()
                                        }
                                    }
                                    Layout.alignment: Qt.AlignVCenter
                                    visible: updateRow.phase !== "downloading" && updateRow.phase !== "verifying"
                                             && updateRow.phase !== "closing"
                                    enabled: updateRow.supported
                                    cornerRadius: Theme.hoverRadius
                                    kind: updateRow.phase === "available" || updateRow.phase === "ready"
                                          ? "primary" : "plain"
                                    text: updateRow.phase === "available" ? "See what's new"
                                        : updateRow.phase === "ready" ? "Restart now"
                                        : updateRow.phase === "failed" ? "Try again" : "Check now"
                                    spins: true
                                    busy: updateRow.phase === "checking"
                                    onClicked: padActivate()
                                }
                            }

                            Heading {
                                text: "Data"
                            }

                            // The IGDB catalog Discover picks from: every platform, plus
                            // the Steam-popular PC games IGDB has too few ratings
                            // for. It refreshes itself every five days; this
                            // starts one now. The current picks stay until the new
                            // catalog is stored.
                            RowLayout {
                                id: catalogRow
                                Layout.fillWidth: true
                                spacing: 14

                                readonly property bool busy:
                                    !!settingsRoot.api && settingsRoot.api.catalogRefreshing
                                // The last refresh's failure, if it failed. Cleared
                                // when a new one starts.
                                property string failure: ""

                                Connections {
                                    target: settingsRoot.api
                                    ignoreUnknownSignals: true
                                    function onCatalogRefreshFinished(ok, details) {
                                        catalogRow.failure = ok ? "" : (details || "The download failed.")
                                    }
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    // Its texts are held to a width that reads well; it is not.
                                    Layout.maximumWidth: Number.POSITIVE_INFINITY
                                    spacing: 3

                                    Text {
                                        text: "IGDB game catalog"
                                        color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: {
                                            const api = settingsRoot.api
                                            if (!api) return ""
                                            if (catalogRow.busy) {
                                                const n = api.catalogFetched
                                                return (api.catalogPhase || "Downloading")
                                                       + (n > 0 ? " — " + n + " games" : "") + "…"
                                            }
                                            if (catalogRow.failure !== "")
                                                return catalogRow.failure
                                            const age = api.catalogAgeDays
                                            let when
                                            if (age < 0) when = "Not downloaded yet."
                                            else if (age < 1) when = "Downloaded today."
                                            else {
                                                const d = Math.floor(age)
                                                when = "Downloaded " + d + (d === 1 ? " day" : " days") + " ago."
                                            }
                                            return when + (age >= 0 && !api.fullCatalogFetched
                                                           ? " Steam games and other platforms aren't in it yet."
                                                           : " Refreshes itself every 5 days; takes about 5 minutes.")
                                        }
                                        color: catalogRow.failure !== "" && !catalogRow.busy
                                               ? Theme.caution : Theme.textSecondary
                                        Layout.maximumWidth: 620
                                        font.pixelSize: 14
                                        wrapMode: Text.WordWrap
                                    }
                                }

                                PillButton {
                                    id: catalogButton
                                    readonly property bool padTarget: true
                                    function padActivate() {
                                        if (catalogRow.busy) return
                                        catalogRow.failure = ""
                                        if (settingsRoot.api)
                                            settingsRoot.api.refreshCatalog()
                                    }
                                    Layout.alignment: Qt.AlignVCenter
                                    text: "Refresh"
                                    spins: true
                                    busy: catalogRow.busy
                                    onClicked: padActivate()
                                }
                            }

                            RowRule { }

                            // Every library game's SteamGridDB grid, banner and logo,
                            // downloaded again through a full scan. The old art stays
                            // on the cards until the new art is in, and stays for good
                            // where SteamGridDB sends nothing this time.
                            RowLayout {
                                id: artworkRow
                                Layout.fillWidth: true
                                spacing: 14

                                readonly property bool busy:
                                    !!settingsRoot.api && settingsRoot.api.artworkRefreshing
                                // The last refresh's outcome, cleared when a new one
                                // starts.
                                property string outcome: ""
                                property bool failed: false

                                function start() {
                                    if (artworkRow.busy || !settingsRoot.api) return
                                    artworkRow.outcome = ""
                                    artworkRow.failed = false
                                    settingsRoot.api.refreshArtwork()
                                }

                                Connections {
                                    target: settingsRoot.api
                                    ignoreUnknownSignals: true
                                    function onArtworkRefreshFinished(ok, details) {
                                        artworkRow.outcome = details || ""
                                        artworkRow.failed = !ok
                                    }
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    // Its texts are held to a width that reads well; it is not.
                                    Layout.maximumWidth: Number.POSITIVE_INFINITY
                                    spacing: 3

                                    Text {
                                        text: "Artwork"
                                        color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: {
                                            const api = settingsRoot.api
                                            if (!api) return ""
                                            if (artworkRow.busy) {
                                                if (api.scanPhase === "Refreshing artwork" && api.scanTotal > 0)
                                                    return "Downloading — " + api.scanDone + " of "
                                                           + api.scanTotal + " games…"
                                                return "Waiting for the library scan…"
                                            }
                                            if (artworkRow.outcome !== "")
                                                return artworkRow.outcome
                                            return "Downloads every game's cover, banner and logo from "
                                                   + "SteamGridDB again. Current art stays until the new art is in."
                                        }
                                        color: artworkRow.failed && !artworkRow.busy
                                               ? Theme.caution : Theme.textSecondary
                                        Layout.maximumWidth: 620
                                        font.pixelSize: 14
                                        wrapMode: Text.WordWrap
                                    }
                                }

                                PillButton {
                                    id: artworkButton
                                    readonly property bool padTarget: true
                                    function padActivate() { artworkRow.start() }
                                    Layout.alignment: Qt.AlignVCenter
                                    text: "Refresh"
                                    spins: true
                                    busy: artworkRow.busy
                                    onClicked: padActivate()
                                }
                            }
                        }
                    }

                    // ── PAGE: UI ─────────────────────────────────────────────
                    Item {
                        id: uiPage
                    ColumnLayout {
                        anchors { top: parent.top; topMargin: 28; bottom: parent.bottom }
                        width: settingsRoot.pageWidth
                        spacing: 18

                        Heading {
                            Layout.topMargin: 0
                            text: "Game cards"
                            opacity: settingsRoot.ghosted ? 0 : 1
                            Behavior on opacity { NumberAnimation { duration: 150 } }
                        }

                        // Library, Recommendations, Wishlist and Browse's
                        // results all follow it; the Browse rails do not. Held,
                        // it ghosts the panel (see `ghosted`) so the cards can be
                        // watched resizing, and it is saved once, on release.
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 16

                            ColumnLayout {
                                Layout.fillWidth: true
                                // Its texts are held to a width that reads well; it is not.
                                Layout.maximumWidth: Number.POSITIVE_INFINITY
                                spacing: 3
                                opacity: settingsRoot.ghosted ? 0 : 1
                                Behavior on opacity { NumberAnimation { duration: 150 } }

                                Text {
                                    text: "Game card size"
                                    color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                }
                                Text {
                                    Layout.fillWidth: true
                                    Layout.maximumWidth: 460
                                    text: "How large the cover art is on Library, Recommendations, Wishlist "
                                          + "and Browse search results. 100% is the original size."
                                    color: Theme.textSecondary; font.pixelSize: 14
                                    wrapMode: Text.WordWrap
                                }
                            }

                            Slider {
                                id: cardSizeSlider

                                // A pad stop: left/right on it, or the right
                                // stick from anywhere on the page, move it.
                                readonly property bool padTarget: true
                                readonly property bool padSlider: true
                                readonly property Item padFrame: parent
                                function padActivate() {}
                                function padStep(direction) {
                                    settingsRoot.slideCardSize(direction === "right" ? 0.05 : -0.05)
                                    return true
                                }

                                HoverHandler { cursorShape: Qt.PointingHandCursor }

                                Layout.preferredWidth: 200
                                Layout.alignment: Qt.AlignVCenter
                                implicitHeight: 32
                                padding: 0

                                // Matches the bridge's clamp. Below 0.7 the PLAY
                                // strip no longer fits across the cover.
                                //
                                // No step: the handle, and the cards with it,
                                // follow the pointer continuously. The cover
                                // sizes round to whole pixels on their own.
                                from: 0.7; to: 1.2

                                // api.cardScale is the source of truth, but
                                // dragging makes Slider write `value` itself --
                                // the Binding element again, as on the switches.
                                // Held off mid-drag, so the commit on release
                                // cannot snap the handle back first.
                                Binding {
                                    target: cardSizeSlider
                                    property: "value"
                                    value: settingsRoot.api ? settingsRoot.api.cardScale : 0.85
                                    when: !cardSizeSlider.pressed && !settingsRoot.padSliding
                                }

                                onMoved: settingsRoot.cardScalePreview = cardSizeSlider.value
                                onPressedChanged: {
                                    if (cardSizeSlider.pressed) {
                                        settingsRoot.cardScalePreview = cardSizeSlider.value;
                                        return;
                                    }
                                    if (settingsRoot.api)
                                        // Saved as a whole percent, which is
                                        // also what the readout shows.
                                        settingsRoot.api.setCardScale(
                                            Math.round(cardSizeSlider.value * 100) / 100);
                                    settingsRoot.cardScalePreview = -1;
                                }

                                background: Rectangle {
                                    x: cardSizeSlider.leftPadding
                                    y: cardSizeSlider.topPadding + cardSizeSlider.availableHeight / 2 - height / 2
                                    width: cardSizeSlider.availableWidth
                                    height: 6; radius: 3
                                    color: settingsRoot.ghosted ? "transparent" : Theme.bgSurface
                                    border.width: 1
                                    border.color: settingsRoot.ghosted ? Theme.ghostLine : Theme.borderMuted
                                    Behavior on color { ColorAnimation { duration: 150 } }
                                    Behavior on border.color { ColorAnimation { duration: 150 } }

                                    Rectangle {
                                        width: cardSizeSlider.visualPosition * parent.width
                                        height: parent.height; radius: 3
                                        color: settingsRoot.ghosted ? "transparent" : Theme.blue
                                        border.width: settingsRoot.ghosted ? 1 : 0
                                        border.color: Theme.ghostLine
                                        Behavior on color { ColorAnimation { duration: 150 } }
                                    }
                                }

                                handle: Rectangle {
                                    x: cardSizeSlider.leftPadding
                                       + cardSizeSlider.visualPosition * (cardSizeSlider.availableWidth - width)
                                    y: cardSizeSlider.topPadding + cardSizeSlider.availableHeight / 2 - height / 2
                                    width: 20; height: 20; radius: 10
                                    color: settingsRoot.ghosted ? "transparent"
                                         : (cardSizeSlider.hovered ? Theme.bgPressed : Theme.accent)
                                    border.width: settingsRoot.ghosted ? 2 : 0
                                    border.color: Theme.ghostText
                                    Behavior on color { ColorAnimation { duration: 150 } }
                                }
                            }

                            // Stays readable while ghosted: it is the one
                            // thing worth reading mid-drag.
                            Text {
                                Layout.preferredWidth: 48
                                horizontalAlignment: Text.AlignRight
                                text: Math.round(cardSizeSlider.value * 100) + "%"
                                color: settingsRoot.ghosted ? Theme.ghostText : Theme.textPrimary
                                font.pixelSize: 16; font.weight: Font.Bold
                                Behavior on color { ColorAnimation { duration: 150 } }
                            }

                            PillButton {
                                readonly property bool padTarget: true
                                function padActivate() {
                                    if (settingsRoot.api)
                                        settingsRoot.api.setCardScale(settingsRoot.defaultCardScale)
                                }
                                text: "Reset"
                                enabled: Math.abs(cardSizeSlider.value - settingsRoot.defaultCardScale) > 0.004
                                visible: !settingsRoot.ghosted || enabled
                                Binding on opacity { when: settingsRoot.ghosted; value: 0 }
                                onClicked: padActivate()
                            }
                        }

                        RowRule { opacity: settingsRoot.ghosted ? 0 : 1 }

                        // The name and store mark under the Library, Favorites
                        // and Played covers. On by default: the art carries the
                        // card. Played and Favorites keep their caption line.
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 14
                            opacity: settingsRoot.ghosted ? 0 : 1
                            Behavior on opacity { NumberAnimation { duration: 150 } }

                            ColumnLayout {
                                Layout.fillWidth: true
                                // Its texts are held to a width that reads well; it is not.
                                Layout.maximumWidth: Number.POSITIVE_INFINITY
                                spacing: 3

                                Text {
                                    text: "Hide game names"
                                    color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                }

                                Text {
                                    Layout.fillWidth: true
                                    Layout.maximumWidth: 620
                                    text: "Drops the name and store logo below the Library, "
                                          + "Favorites and Played cards, leaving the cover art."
                                    color: Theme.textSecondary; font.pixelSize: 14
                                    wrapMode: Text.WordWrap
                                }
                            }

                            Switch {
                                id: hideTitlesSwitch
                                // A pad stop; the ring goes round the whole row.
                                readonly property bool padTarget: true
                                readonly property Item padFrame: parent
                                function padActivate() { settingsRoot.flipSwitch(hideTitlesSwitch) }

                                HoverHandler { cursorShape: Qt.PointingHandCursor }

                                Layout.alignment: Qt.AlignVCenter
                                Layout.rightMargin: 8
                                padding: 0
                                implicitWidth: 46
                                implicitHeight: 26

                                Binding {
                                    target: hideTitlesSwitch
                                    property: "checked"
                                    value: settingsRoot.api ? settingsRoot.api.hideCardTitles : true
                                }

                                onToggled: {
                                    if (settingsRoot.api)
                                        settingsRoot.api.setHideCardTitles(hideTitlesSwitch.checked);
                                }

                                indicator: SwitchTrack { on: hideTitlesSwitch.checked }

                                contentItem: Item {}
                            }
                        }

                        Heading {
                            text: "Browse"
                            opacity: settingsRoot.ghosted ? 0 : 1
                            Behavior on opacity { NumberAnimation { duration: 150 } }
                        }

                        // The interest floor for all three Browse rails --
                        // newly announced, new releases and upcoming. On by
                        // default: without it they fill with placeholders.
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 14
                            opacity: settingsRoot.ghosted ? 0 : 1
                            Behavior on opacity { NumberAnimation { duration: 150 } }

                            ColumnLayout {
                                Layout.fillWidth: true
                                // Its texts are held to a width that reads well; it is not.
                                Layout.maximumWidth: Number.POSITIVE_INFINITY
                                spacing: 3

                                Text {
                                    text: "Only hyped games"
                                    color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                }

                                Text {
                                    Layout.fillWidth: true
                                    Layout.maximumWidth: 620
                                    text: "In Newly Announced, New Releases and Upcoming, "
                                          + "hides games few people on IGDB are following, "
                                          + "which are mostly placeholder listings."
                                    color: Theme.textSecondary; font.pixelSize: 14
                                    wrapMode: Text.WordWrap
                                }
                            }

                            Switch {
                                id: browseHypedSwitch
                                // A pad stop; the ring goes round the whole row.
                                readonly property bool padTarget: true
                                readonly property Item padFrame: parent
                                function padActivate() { settingsRoot.flipSwitch(browseHypedSwitch) }

                                HoverHandler { cursorShape: Qt.PointingHandCursor }

                                Layout.alignment: Qt.AlignVCenter
                                Layout.rightMargin: 8
                                padding: 0
                                implicitWidth: 46
                                implicitHeight: 26

                                Binding {
                                    target: browseHypedSwitch
                                    property: "checked"
                                    value: settingsRoot.api ? settingsRoot.api.browseHypedOnly : true
                                }

                                onToggled: {
                                    if (settingsRoot.api)
                                        settingsRoot.api.setBrowseHypedOnly(browseHypedSwitch.checked);
                                }

                                indicator: SwitchTrack { on: browseHypedSwitch.checked }

                                contentItem: Item {}
                            }
                        }

                        // Holds the rows at the top of the page.
                        Item { Layout.fillHeight: true }
                    }
                    }

                    // ── PAGE: Appearances ────────────────────────────────────
                    Item {
                        id: appearancesPage

                        ColumnLayout {
                            y: 28
                            width: settingsRoot.pageWidth
                            spacing: 18

                            Heading {
                                Layout.topMargin: 0
                                text: "Game page"
                            }
                            Text {
                                Layout.fillWidth: true
                                Layout.maximumWidth: 620
                                text: "How a game's own page looks when you open it from any tab."
                                color: Theme.textSecondary; font.pixelSize: 14
                                wrapMode: Text.WordWrap
                            }
                            Flow {
                                Layout.fillWidth: true
                                spacing: 20
                                PageLook {
                                    label: "Current"
                                    note: "Fills the page, beside the menu"
                                    chosen: !(settingsRoot.api && settingsRoot.api.classicGamePage)
                                    onPicked: if (settingsRoot.api) settingsRoot.api.setClassicGamePage(false)
                                }
                                PageLook {
                                    label: "Previous"
                                    note: "Opens over a blurred launcher"
                                    classic: true
                                    chosen: !!settingsRoot.api && settingsRoot.api.classicGamePage
                                    onPicked: if (settingsRoot.api) settingsRoot.api.setClassicGamePage(true)
                                }
                            }

                            // Where the shuffle button is (ArtSwapButton.qml), which
                            // shows only with Alt held.
                            Heading {
                                text: "Game artwork"
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 16
                                Rectangle {
                                    implicitWidth: 44; implicitHeight: 44; radius: 10
                                    color: Theme.bgRaised
                                    Image {
                                        anchors.centerIn: parent
                                        width: 20; height: 20
                                        source: "assets/shuffle.png"
                                        sourceSize: Qt.size(40, 40)
                                    }
                                }
                                Text {
                                    Layout.fillWidth: true
                                    Layout.maximumWidth: 560
                                    text: settingsRoot.api && settingsRoot.api.classicGamePage
                                          ? "Hold Alt over an installed game's card, or Alt-click its page, to show this "
                                            + "button. Click it for a different cover, banner or logo."
                                          : "Hold Alt over an installed game's card or on its page to show this button. "
                                            + "Click it for a different cover, banner or logo."
                                    color: Theme.textSecondary; font.pixelSize: 16
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }
                    }

                    // ── PAGE: Directories ────────────────────────────────────
                    Item {
                    ColumnLayout {
                        anchors { top: parent.top; topMargin: 28; bottom: parent.bottom; bottomMargin: 28 }
                        width: settingsRoot.pageWidth
                        spacing: 14

                        Heading {
                            Layout.topMargin: 0
                            text: "Game folders"
                            note: "Folders Vortex scans for locally installed games."
                        }

                        Text {
                            Layout.fillWidth: true
                            Layout.topMargin: 10
                            visible: dirList.count === 0
                            text: "No game folders configured yet. Use the button below to add one."
                            color: Theme.textSecondary; font.pixelSize: 16
                            wrapMode: Text.WordWrap
                        }

                        ListView {
                            id: dirList
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.maximumHeight: Math.max(1, dirList.contentHeight)
                            visible: dirList.count > 0
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            model: settingsRoot.api ? settingsRoot.api.localDirectories : []
                            ScrollBar.vertical: VortexScrollBar { }

                            delegate: ListRow {
                                id: dirRow
                                required property string modelData
                                required property int index

                                readonly property bool armed: settingsRoot.armedIndex === dirRow.index
                                readonly property bool padFocused:
                                    settingsRoot.padShowing && settingsRoot.padLevel === "page"
                                    && settingsRoot.padRow === dirRow.index

                                width: dirList.width - (dirList.contentHeight > dirList.height + 1 ? 14 : 0)
                                height: 60
                                folder: true

                                Text {
                                    anchors {
                                        left: parent.left; leftMargin: 34
                                        right: dirRow.armed ? dirConfirm.left : dirRemove.left; rightMargin: 16
                                        verticalCenter: parent.verticalCenter
                                    }
                                    text: dirRow.modelData
                                    color: Theme.textPrimary; font.pixelSize: 16
                                    elide: Text.ElideMiddle
                                }

                                // Confirm step: removing deletes artwork, so never one click.
                                Row {
                                    id: dirConfirm
                                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                    spacing: 8
                                    visible: dirRow.armed

                                    PillButton {
                                        text: "Remove"
                                        kind: "danger"
                                        size: 38
                                        focused: dirRow.padFocused && settingsRoot.padArmedChoice === 0
                                        onClicked: settingsRoot.removeDirectory(dirRow.modelData)
                                    }
                                    PillButton {
                                        text: "Cancel"
                                        size: 38
                                        focused: dirRow.padFocused && settingsRoot.padArmedChoice === 1
                                        onClicked: settingsRoot.armedIndex = -1
                                    }
                                }

                                RemoveButton {
                                    id: dirRemove
                                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                    visible: !dirRow.armed
                                    label: "Stop looking in this folder"
                                    onClicked: settingsRoot.armedIndex = dirRow.index
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.topMargin: 4
                            spacing: 16

                            PillButton {
                                id: addDirButton
                                text: "Add folder"
                                kind: "primary"
                                onClicked: settingsRoot.requestAddDirectory()
                            }
                            Text {
                                Layout.fillWidth: true
                                text: settingsRoot.statusMessage
                                color: Theme.textSecondary; font.pixelSize: 15
                                elide: Text.ElideRight
                            }
                        }
                        Item { Layout.fillHeight: true; Layout.preferredHeight: 0 }
                    }
                    }

                    // ── PAGE: Emulators ──────────────────────────────────────
                    //
                    // The selected platform's emulators and game folders, a section
                    // per entry in emuPlatforms with only its own showing, and
                    // under it what they all share: finding and adding emulators,
                    // and the status line. README.md says which emulators and
                    // folders each platform takes.
                    Item {
                    ListView {
                        id: platformList
                        anchors.fill: parent
                        visible: !settingsRoot.consoleOpen
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        model: settingsRoot.emuPlatforms
                        ScrollBar.vertical: VortexScrollBar { }
                        header: Column {
                            width: settingsRoot.pageWidth
                            topPadding: 28
                            bottomPadding: 14
                            Heading {
                                width: parent.width
                                text: "Emulators"
                                note: "Choose a console to set up what plays its games."
                            }
                        }
                        footer: Item { width: 1; height: 40 }

                        delegate: ListRow {
                            id: platformRow
                            required property var modelData
                            required property int index
                            readonly property var emulators:
                                (settingsRoot.api && settingsRoot.api[platformRow.modelData.list]) || []
                            readonly property bool padFocused:
                                settingsRoot.padShowing && settingsRoot.padLevel === "platforms"
                                && settingsRoot.emuPlatform === platformRow.modelData.id
                            readonly property bool hovered: platformArea.containsMouse && !settingsRoot.padInControl
                            width: settingsRoot.pageWidth
                            height: 60
                            Accessible.role: Accessible.Button
                            Accessible.name: platformRow.modelData.name
                            Accessible.onPressAction: settingsRoot.openConsole(platformRow.modelData.id)

                            Rectangle {
                                anchors { fill: parent; topMargin: 3; bottomMargin: 4 }
                                radius: 6
                                color: platformRow.hovered || platformRow.padFocused ? Theme.bgControl : "transparent"
                                border.width: platformRow.padFocused ? 2 : 0
                                border.color: Theme.focusRing
                            }
                            Text {
                                anchors {
                                    left: parent.left; leftMargin: 10
                                    right: platformState.left; rightMargin: 16
                                    verticalCenter: parent.verticalCenter
                                }
                                text: platformRow.modelData.name
                                color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                elide: Text.ElideRight
                            }
                            Text {
                                id: platformState
                                anchors { right: platformGo.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                                text: settingsRoot.setUpText(platformRow.emulators)
                                color: Theme.textSecondary; font.pixelSize: 16
                            }
                            LineIcon {
                                id: platformGo
                                anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                name: "right"; size: 16; weight: 3
                            }
                            MouseArea {
                                id: platformArea
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: settingsRoot.openConsole(platformRow.modelData.id)
                            }
                        }
                    }
                    Flickable {
                        id: emulatorsPage
                        anchors.fill: parent
                        visible: settingsRoot.consoleOpen
                        onContentYChanged: settingsRoot.updateRing()
                        onContentHeightChanged: settingsRoot.showStatusLine()
                        onHeightChanged: settingsRoot.showStatusLine()
                        onMovementStarted: settingsRoot.statusWanted = false

                        clip: true
                        contentWidth: width
                        contentHeight: emulatorsColumn.height + 68
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: VortexScrollBar { }

                        ColumnLayout {
                            id: emulatorsColumn
                            y: 28
                            width: settingsRoot.pageWidth
                            spacing: 14

                            PillButton {
                                readonly property bool padTarget: true
                                function padActivate() { settingsRoot.closeConsole() }
                                icon: "left"
                                text: "All consoles"
                                onClicked: padActivate()
                            }

                            // ── The same for every platform: adding emulators ──
                            RowLayout {
                                Layout.fillWidth: true
                                Layout.topMargin: 10
                                spacing: 10

                                Text {
                                    Layout.fillWidth: true
                                    text: settingsRoot.emuPlatforms[settingsRoot.emuPlatformIndex].name
                                    color: Theme.textPrimary
                                    font.pixelSize: 21; font.weight: Font.Bold; font.letterSpacing: -0.3
                                    elide: Text.ElideRight
                                }
                                PillButton {
                                    readonly property bool padTarget: true
                                    function padActivate() { emuFolderDialog.open() }
                                    text: "Scan a folder"
                                    onClicked: padActivate()
                                }
                                PillButton {
                                    readonly property bool padTarget: true
                                    function padActivate() { emuFileDialog.open() }
                                    text: "Add emulator"
                                    kind: "primary"
                                    onClicked: padActivate()
                                }
                            }
                            RowRule { }

                            // ── Nintendo Switch: every emulator in use, with a default
                            // and a choice per game.
                            Column {
                                id: switchSection
                                visible: settingsRoot.emuPlatform === "switch"
                                Layout.fillWidth: true
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.switchEmulators : []

                                Text {
                                    visible: switchSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: settingsRoot.api && settingsRoot.api.switchScanning
                                          ? "Looking for emulators…"
                                          : "No Switch emulator set up yet. Scan the folder it is in, or add its exe."
                                    color: Theme.textSecondary; font.pixelSize: 16
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: switchSection.emulators
                                    delegate: ListRow {
                                        id: emuRow
                                        required property var modelData
                                        width: emulatorsColumn.width

                                        Column {
                                            anchors {
                                                left: parent.left
                                                right: emuButtons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: emuRow.modelData.brand
                                                      + (emuRow.modelData.version ? "  " + emuRow.modelData.version : "")
                                                color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (emuRow.modelData.missing ? "Missing: " : "") + emuRow.modelData.exe
                                                color: emuRow.modelData.missing ? Theme.dangerText : Theme.textSecondary
                                                font.pixelSize: 14
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: emuButtons
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            PillButton {
                                                id: defaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultSwitchEmulator(emuRow.modelData.id)
                                                }
                                                readonly property bool isDefault: emuRow.modelData.isDefault === true
                                                text: defaultPill.isDefault ? "Default" : "Make default"
                                                active: defaultPill.isDefault
                                                size: 38
                                                onClicked: defaultPill.padActivate()
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            RemoveButton {
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeSwitchEmulator(emuRow.modelData.id)
                                                }
                                                label: "Remove from Vortex"
                                                onClicked: padActivate()
                                            }
                                        }
                                    }
                                }
                            }

                            // The folders the emulators' own configs list, read-only.
                            Column {
                                visible: settingsRoot.emuPlatform === "switch"
                                Layout.fillWidth: true
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.switchRomFolders : []

                                Text {
                                    text: parent.folders.length === 0
                                          ? "No game folders yet. Add one in your emulator." : "Game folders"
                                    topPadding: 24
                                    color: Theme.textPrimary; font.pixelSize: 21; font.weight: Font.Bold; font.letterSpacing: -0.3
                                }
                                Repeater {
                                    model: parent.folders
                                    delegate: FolderLine {
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        path: modelData.path + "   (" + modelData.from + (modelData.missing ? ", missing" : "") + ")"
                                        missing: modelData.missing === true
                                    }
                                }
                            }

                            // ── Nintendo 3DS: Azahar, the one emulator Vortex
                            // starts 3DS games in, and the folders its config lists.
                            Column {
                                id: n3dsSection
                                visible: settingsRoot.emuPlatform === "3ds"
                                Layout.fillWidth: true
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.n3dsEmulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.n3dsRomFolders : []

                                Text {
                                    visible: n3dsSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "Azahar is not set up yet. Scan the folder it is in, or add azahar.exe."
                                    color: Theme.textSecondary; font.pixelSize: 16
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: n3dsSection.emulators
                                    delegate: ListRow {
                                        id: n3dsRow
                                        required property var modelData
                                        width: emulatorsColumn.width

                                        Column {
                                            anchors {
                                                left: parent.left
                                                right: n3dsRemove.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: n3dsRow.modelData.brand
                                                      + (n3dsRow.modelData.version ? "  " + n3dsRow.modelData.version : "")
                                                color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (n3dsRow.modelData.missing ? "Missing: " : "") + n3dsRow.modelData.exe
                                                color: n3dsRow.modelData.missing ? Theme.dangerText : Theme.textSecondary
                                                font.pixelSize: 14
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        // Takes it out of Vortex only; nothing on disk is touched.
                                        RemoveButton {
                                            id: n3dsRemove
                                            readonly property bool padTarget: true
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeN3dsEmulator()
                                            }
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            label: "Remove from Vortex"
                                            onClicked: padActivate()
                                        }
                                    }
                                }

                                Text {
                                    text: n3dsSection.folders.length === 0 ? "No game folders yet. Add one in Azahar." : "Game folders"
                                    topPadding: 24
                                    color: Theme.textPrimary; font.pixelSize: 21; font.weight: Font.Bold; font.letterSpacing: -0.3
                                }
                                Repeater {
                                    model: n3dsSection.folders
                                    delegate: FolderLine {
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        path: modelData.path + "   (" + modelData.from + (modelData.missing ? ", missing" : "") + ")"
                                        missing: modelData.missing === true
                                    }
                                }
                            }

                            // ── Nintendo DS: melonDS, DeSmuME and RetroArch (a row
                            // per DS core), with a default and a choice per game
                            // like the Switch emulators. None of them keeps a
                            // list of game folders, so the folders are the ones
                            // their configs point at plus the ones added here.
                            Column {
                                id: dsSection
                                visible: settingsRoot.emuPlatform === "ds"
                                Layout.fillWidth: true
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.dsEmulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.dsRomFolders : []

                                Text {
                                    visible: dsSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No DS emulator set up yet. Scan the folder melonDS, DeSmuME or RetroArch is in."
                                    color: Theme.textSecondary; font.pixelSize: 16
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: dsSection.emulators
                                    delegate: ListRow {
                                        id: dsRow
                                        required property var modelData
                                        width: emulatorsColumn.width

                                        Column {
                                            anchors {
                                                left: parent.left
                                                right: dsButtons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: dsRow.modelData.brand
                                                      + (dsRow.modelData.version ? "  " + dsRow.modelData.version : "")
                                                color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (dsRow.modelData.missing ? "Missing: " : "")
                                                      + (dsRow.modelData.core ? dsRow.modelData.core : dsRow.modelData.exe)
                                                color: dsRow.modelData.missing ? Theme.dangerText : Theme.textSecondary
                                                font.pixelSize: 14
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: dsButtons
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            PillButton {
                                                id: dsDefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultDsEmulator(dsRow.modelData.id)
                                                }
                                                readonly property bool isDefault: dsRow.modelData.isDefault === true
                                                text: dsDefaultPill.isDefault ? "Default" : "Make default"
                                                active: dsDefaultPill.isDefault
                                                size: 38
                                                onClicked: dsDefaultPill.padActivate()
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            RemoveButton {
                                                id: dsRemove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeDsEmulator(dsRow.modelData.id)
                                                }
                                                label: "Remove from Vortex"
                                                onClicked: padActivate()
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: dsSection.folders.length === 0 ? "No DS game folders yet." : "Game folders"
                                    topPadding: 24
                                    color: Theme.textPrimary; font.pixelSize: 21; font.weight: Font.Bold; font.letterSpacing: -0.3
                                }
                                Repeater {
                                    model: dsSection.folders
                                    delegate: ListRow {
                                        id: dsFolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56
                                        folder: true

                                        Text {
                                            anchors {
                                                left: parent.left; leftMargin: 34
                                                right: dsFolderRemove.visible ? dsFolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: dsFolderRow.modelData.path + "   ("
                                                  + (dsFolderRow.modelData.own ? "added here" : dsFolderRow.modelData.from)
                                                  + (dsFolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: dsFolderRow.modelData.missing ? Theme.dangerText
                                                 : dsFolderRow.modelData.own ? Theme.textPrimary : Theme.textSecondary
                                            font.pixelSize: 16
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        RemoveButton {
                                            id: dsFolderRemove
                                            visible: dsFolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeDsRomFolder(dsFolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            label: "Stop looking in this folder"
                                            onClicked: padActivate()
                                        }
                                    }
                                }

                                Item { width: 1; height: 14 }

                                PillButton {
                                    readonly property bool padTarget: true
                                    function padActivate() { dsFolderDialog.open() }
                                    text: "Add DS folder"
                                    size: 40
                                    onClicked: padActivate()
                                }

                                FolderDialog {
                                    id: dsFolderDialog
                                    title: "Folder you keep DS ROMs in"
                                    onAccepted: {
                                        if (!settingsRoot.api) return
                                        settingsRoot.api.addDsRomFolder(String(dsFolderDialog.selectedFolder))
                                        settingsRoot.switchStatus = "DS folder added \u2014 rescanning library\u2026"
                                    }
                                }
                            }

                            // ── Nintendo 64: Gopher64 and RetroArch's N64 cores,
                            // with a default and a choice per game like the N64 ones.
                            // The folders are Gopher64's ROM folder and recent ROMs,
                            // RetroArch's playlists, plus the ones added here.
                            Column {
                                id: n64Section
                                visible: settingsRoot.emuPlatform === "n64"
                                Layout.fillWidth: true
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.n64Emulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.n64RomFolders : []

                                Text {
                                    visible: n64Section.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No N64 emulator set up yet. Scan the folder Gopher64 or RetroArch is in. RetroArch needs its Mupen64Plus-Next or ParaLLEl N64 core."
                                    color: Theme.textSecondary; font.pixelSize: 16
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: n64Section.emulators
                                    delegate: ListRow {
                                        id: n64Row
                                        required property var modelData
                                        width: emulatorsColumn.width

                                        Column {
                                            anchors {
                                                left: parent.left
                                                right: n64Buttons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: n64Row.modelData.brand
                                                      + (n64Row.modelData.version ? "  " + n64Row.modelData.version : "")
                                                color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (n64Row.modelData.missing ? "Missing: " : "")
                                                      + (n64Row.modelData.core ? n64Row.modelData.core : n64Row.modelData.exe)
                                                color: n64Row.modelData.missing ? Theme.dangerText : Theme.textSecondary
                                                font.pixelSize: 14
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: n64Buttons
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            PillButton {
                                                id: n64DefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultN64Emulator(n64Row.modelData.id)
                                                }
                                                readonly property bool isDefault: n64Row.modelData.isDefault === true
                                                text: n64DefaultPill.isDefault ? "Default" : "Make default"
                                                active: n64DefaultPill.isDefault
                                                size: 38
                                                onClicked: n64DefaultPill.padActivate()
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            RemoveButton {
                                                id: n64Remove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeN64Emulator(n64Row.modelData.id)
                                                }
                                                label: "Remove from Vortex"
                                                onClicked: padActivate()
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: n64Section.folders.length === 0 ? "No N64 game folders yet." : "Game folders"
                                    topPadding: 24
                                    color: Theme.textPrimary; font.pixelSize: 21; font.weight: Font.Bold; font.letterSpacing: -0.3
                                }
                                Repeater {
                                    model: n64Section.folders
                                    delegate: ListRow {
                                        id: n64FolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56
                                        folder: true

                                        Text {
                                            anchors {
                                                left: parent.left; leftMargin: 34
                                                right: n64FolderRemove.visible ? n64FolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: n64FolderRow.modelData.path + "   ("
                                                  + (n64FolderRow.modelData.own ? "added here" : n64FolderRow.modelData.from)
                                                  + (n64FolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: n64FolderRow.modelData.missing ? Theme.dangerText
                                                 : n64FolderRow.modelData.own ? Theme.textPrimary : Theme.textSecondary
                                            font.pixelSize: 16
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        RemoveButton {
                                            id: n64FolderRemove
                                            visible: n64FolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeN64RomFolder(n64FolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            label: "Stop looking in this folder"
                                            onClicked: padActivate()
                                        }
                                    }
                                }

                                Item { width: 1; height: 14 }

                                PillButton {
                                    readonly property bool padTarget: true
                                    function padActivate() { n64FolderDialog.open() }
                                    text: "Add N64 folder"
                                    size: 40
                                    onClicked: padActivate()
                                }

                                FolderDialog {
                                    id: n64FolderDialog
                                    title: "Folder you keep N64 ROMs in"
                                    onAccepted: {
                                        if (!settingsRoot.api) return
                                        settingsRoot.api.addN64RomFolder(String(n64FolderDialog.selectedFolder))
                                        settingsRoot.switchStatus = "N64 folder added \u2014 rescanning library\u2026"
                                    }
                                }
                            }

                            // ── NES: Mesen and RetroArch's NES cores, with a default
                            // and a choice per game like the N64 ones. The folders
                            // are those of Mesen's recent files and RetroArch's
                            // playlists, plus the ones added here.
                            Column {
                                id: nesSection
                                visible: settingsRoot.emuPlatform === "nes"
                                Layout.fillWidth: true
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.nesEmulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.nesRomFolders : []

                                Text {
                                    visible: nesSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No NES emulator set up yet. Scan the folder Mesen or RetroArch is in. RetroArch needs its Mesen, Nestopia, FCEUmm or QuickNES core."
                                    color: Theme.textSecondary; font.pixelSize: 16
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: nesSection.emulators
                                    delegate: ListRow {
                                        id: nesRow
                                        required property var modelData
                                        width: emulatorsColumn.width

                                        Column {
                                            anchors {
                                                left: parent.left
                                                right: nesButtons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: nesRow.modelData.brand
                                                      + (nesRow.modelData.version ? "  " + nesRow.modelData.version : "")
                                                color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (nesRow.modelData.missing ? "Missing: " : "")
                                                      + (nesRow.modelData.core ? nesRow.modelData.core : nesRow.modelData.exe)
                                                color: nesRow.modelData.missing ? Theme.dangerText : Theme.textSecondary
                                                font.pixelSize: 14
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: nesButtons
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            PillButton {
                                                id: nesDefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultNesEmulator(nesRow.modelData.id)
                                                }
                                                readonly property bool isDefault: nesRow.modelData.isDefault === true
                                                text: nesDefaultPill.isDefault ? "Default" : "Make default"
                                                active: nesDefaultPill.isDefault
                                                size: 38
                                                onClicked: nesDefaultPill.padActivate()
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            RemoveButton {
                                                id: nesRemove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeNesEmulator(nesRow.modelData.id)
                                                }
                                                label: "Remove from Vortex"
                                                onClicked: padActivate()
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: nesSection.folders.length === 0 ? "No NES game folders yet." : "Game folders"
                                    topPadding: 24
                                    color: Theme.textPrimary; font.pixelSize: 21; font.weight: Font.Bold; font.letterSpacing: -0.3
                                }
                                Repeater {
                                    model: nesSection.folders
                                    delegate: ListRow {
                                        id: nesFolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56
                                        folder: true

                                        Text {
                                            anchors {
                                                left: parent.left; leftMargin: 34
                                                right: nesFolderRemove.visible ? nesFolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: nesFolderRow.modelData.path + "   ("
                                                  + (nesFolderRow.modelData.own ? "added here" : nesFolderRow.modelData.from)
                                                  + (nesFolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: nesFolderRow.modelData.missing ? Theme.dangerText
                                                 : nesFolderRow.modelData.own ? Theme.textPrimary : Theme.textSecondary
                                            font.pixelSize: 16
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        RemoveButton {
                                            id: nesFolderRemove
                                            visible: nesFolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeNesRomFolder(nesFolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            label: "Stop looking in this folder"
                                            onClicked: padActivate()
                                        }
                                    }
                                }

                                Item { width: 1; height: 14 }

                                PillButton {
                                    readonly property bool padTarget: true
                                    function padActivate() { nesFolderDialog.open() }
                                    text: "Add NES folder"
                                    size: 40
                                    onClicked: padActivate()
                                }

                                FolderDialog {
                                    id: nesFolderDialog
                                    title: "Folder you keep NES ROMs in"
                                    onAccepted: {
                                        if (!settingsRoot.api) return
                                        settingsRoot.api.addNesRomFolder(String(nesFolderDialog.selectedFolder))
                                        settingsRoot.switchStatus = "NES folder added \u2014 rescanning library\u2026"
                                    }
                                }
                            }

                            // ── SNES: Snes9x, bsnes, Mesen and RetroArch's SNES cores,
                            // with a default and a choice per game like the NES ones.
                            // The folders are those of the emulators' recent files,
                            // Snes9x's ROM folder and RetroArch's playlists, plus the
                            // ones added here.
                            Column {
                                id: snesSection
                                visible: settingsRoot.emuPlatform === "snes"
                                Layout.fillWidth: true
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.snesEmulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.snesRomFolders : []

                                Text {
                                    visible: snesSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No SNES emulator set up yet. Scan the folder Snes9x, bsnes, Mesen or RetroArch is in. RetroArch needs its Snes9x, bsnes, bsnes-hd beta or Mesen-S core."
                                    color: Theme.textSecondary; font.pixelSize: 16
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: snesSection.emulators
                                    delegate: ListRow {
                                        id: snesRow
                                        required property var modelData
                                        width: emulatorsColumn.width

                                        Column {
                                            anchors {
                                                left: parent.left
                                                right: snesButtons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: snesRow.modelData.brand
                                                      + (snesRow.modelData.version ? "  " + snesRow.modelData.version : "")
                                                color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (snesRow.modelData.missing ? "Missing: " : "")
                                                      + (snesRow.modelData.core ? snesRow.modelData.core : snesRow.modelData.exe)
                                                color: snesRow.modelData.missing ? Theme.dangerText : Theme.textSecondary
                                                font.pixelSize: 14
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: snesButtons
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            PillButton {
                                                id: snesDefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultSnesEmulator(snesRow.modelData.id)
                                                }
                                                readonly property bool isDefault: snesRow.modelData.isDefault === true
                                                text: snesDefaultPill.isDefault ? "Default" : "Make default"
                                                active: snesDefaultPill.isDefault
                                                size: 38
                                                onClicked: snesDefaultPill.padActivate()
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            RemoveButton {
                                                id: snesRemove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeSnesEmulator(snesRow.modelData.id)
                                                }
                                                label: "Remove from Vortex"
                                                onClicked: padActivate()
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: snesSection.folders.length === 0 ? "No SNES game folders yet." : "Game folders"
                                    topPadding: 24
                                    color: Theme.textPrimary; font.pixelSize: 21; font.weight: Font.Bold; font.letterSpacing: -0.3
                                }
                                Repeater {
                                    model: snesSection.folders
                                    delegate: ListRow {
                                        id: snesFolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56
                                        folder: true

                                        Text {
                                            anchors {
                                                left: parent.left; leftMargin: 34
                                                right: snesFolderRemove.visible ? snesFolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: snesFolderRow.modelData.path + "   ("
                                                  + (snesFolderRow.modelData.own ? "added here" : snesFolderRow.modelData.from)
                                                  + (snesFolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: snesFolderRow.modelData.missing ? Theme.dangerText
                                                 : snesFolderRow.modelData.own ? Theme.textPrimary : Theme.textSecondary
                                            font.pixelSize: 16
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        RemoveButton {
                                            id: snesFolderRemove
                                            visible: snesFolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeSnesRomFolder(snesFolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            label: "Stop looking in this folder"
                                            onClicked: padActivate()
                                        }
                                    }
                                }

                                Item { width: 1; height: 14 }

                                PillButton {
                                    readonly property bool padTarget: true
                                    function padActivate() { snesFolderDialog.open() }
                                    text: "Add SNES folder"
                                    size: 40
                                    onClicked: padActivate()
                                }

                                FolderDialog {
                                    id: snesFolderDialog
                                    title: "Folder you keep SNES ROMs in"
                                    onAccepted: {
                                        if (!settingsRoot.api) return
                                        settingsRoot.api.addSnesRomFolder(String(snesFolderDialog.selectedFolder))
                                        settingsRoot.switchStatus = "SNES folder added \u2014 rescanning library\u2026"
                                    }
                                }
                            }

                            // ── Atari 2600: Stella and RetroArch's Stella core, with a
                            // default and a choice per game like the SNES ones. The
                            // folders are those of Stella's file list and recent ROMs
                            // and RetroArch's playlists, plus the ones added here.
                            Column {
                                id: a2600Section
                                visible: settingsRoot.emuPlatform === "a2600"
                                Layout.fillWidth: true
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.a2600Emulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.a2600RomFolders : []

                                Text {
                                    visible: a2600Section.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No Atari 2600 emulator set up yet. Scan the folder Stella or RetroArch is in. RetroArch needs its Stella core."
                                    color: Theme.textSecondary; font.pixelSize: 16
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: a2600Section.emulators
                                    delegate: ListRow {
                                        id: a2600Row
                                        required property var modelData
                                        width: emulatorsColumn.width

                                        Column {
                                            anchors {
                                                left: parent.left
                                                right: a2600Buttons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: a2600Row.modelData.brand
                                                      + (a2600Row.modelData.version ? "  " + a2600Row.modelData.version : "")
                                                color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (a2600Row.modelData.missing ? "Missing: " : "")
                                                      + (a2600Row.modelData.core ? a2600Row.modelData.core : a2600Row.modelData.exe)
                                                color: a2600Row.modelData.missing ? Theme.dangerText : Theme.textSecondary
                                                font.pixelSize: 14
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: a2600Buttons
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            PillButton {
                                                id: a2600DefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultA2600Emulator(a2600Row.modelData.id)
                                                }
                                                readonly property bool isDefault: a2600Row.modelData.isDefault === true
                                                text: a2600DefaultPill.isDefault ? "Default" : "Make default"
                                                active: a2600DefaultPill.isDefault
                                                size: 38
                                                onClicked: a2600DefaultPill.padActivate()
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            RemoveButton {
                                                id: a2600Remove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeA2600Emulator(a2600Row.modelData.id)
                                                }
                                                label: "Remove from Vortex"
                                                onClicked: padActivate()
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: a2600Section.folders.length === 0 ? "No Atari 2600 game folders yet." : "Game folders"
                                    topPadding: 24
                                    color: Theme.textPrimary; font.pixelSize: 21; font.weight: Font.Bold; font.letterSpacing: -0.3
                                }
                                Repeater {
                                    model: a2600Section.folders
                                    delegate: ListRow {
                                        id: a2600FolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56
                                        folder: true

                                        Text {
                                            anchors {
                                                left: parent.left; leftMargin: 34
                                                right: a2600FolderRemove.visible ? a2600FolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: a2600FolderRow.modelData.path + "   ("
                                                  + (a2600FolderRow.modelData.own ? "added here" : a2600FolderRow.modelData.from)
                                                  + (a2600FolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: a2600FolderRow.modelData.missing ? Theme.dangerText
                                                 : a2600FolderRow.modelData.own ? Theme.textPrimary : Theme.textSecondary
                                            font.pixelSize: 16
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        RemoveButton {
                                            id: a2600FolderRemove
                                            visible: a2600FolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeA2600RomFolder(a2600FolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            label: "Stop looking in this folder"
                                            onClicked: padActivate()
                                        }
                                    }
                                }

                                Item { width: 1; height: 14 }

                                PillButton {
                                    readonly property bool padTarget: true
                                    function padActivate() { a2600FolderDialog.open() }
                                    text: "Add Atari 2600 folder"
                                    size: 40
                                    onClicked: padActivate()
                                }

                                FolderDialog {
                                    id: a2600FolderDialog
                                    title: "Folder you keep Atari 2600 ROMs in"
                                    onAccepted: {
                                        if (!settingsRoot.api) return
                                        settingsRoot.api.addA2600RomFolder(String(a2600FolderDialog.selectedFolder))
                                        settingsRoot.switchStatus = "Atari 2600 folder added \u2014 rescanning library\u2026"
                                    }
                                }
                            }

                            // ── Atari 5200: Altirra and RetroArch's a5200 core,
                            // with a default and a choice per game. The folders are
                            // those of the 5200 games in Altirra's recent list and
                            // RetroArch's playlists, plus the ones added here.
                            Column {
                                id: a5200Section
                                visible: settingsRoot.emuPlatform === "a5200"
                                Layout.fillWidth: true
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.a5200Emulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.a5200RomFolders : []

                                Text {
                                    visible: a5200Section.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No Atari 5200 emulator set up yet. Scan the folder Altirra or RetroArch is in. RetroArch needs its a5200 core."
                                    color: Theme.textSecondary; font.pixelSize: 16
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: a5200Section.emulators
                                    delegate: ListRow {
                                        id: a5200Row
                                        required property var modelData
                                        width: emulatorsColumn.width

                                        Column {
                                            anchors {
                                                left: parent.left
                                                right: a5200Buttons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: a5200Row.modelData.brand
                                                      + (a5200Row.modelData.version ? "  " + a5200Row.modelData.version : "")
                                                color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (a5200Row.modelData.missing ? "Missing: " : "")
                                                      + (a5200Row.modelData.core ? a5200Row.modelData.core : a5200Row.modelData.exe)
                                                color: a5200Row.modelData.missing ? Theme.dangerText : Theme.textSecondary
                                                font.pixelSize: 14
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: a5200Buttons
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            PillButton {
                                                id: a5200DefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultA5200Emulator(a5200Row.modelData.id)
                                                }
                                                readonly property bool isDefault: a5200Row.modelData.isDefault === true
                                                text: a5200DefaultPill.isDefault ? "Default" : "Make default"
                                                active: a5200DefaultPill.isDefault
                                                size: 38
                                                onClicked: a5200DefaultPill.padActivate()
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            RemoveButton {
                                                id: a5200Remove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeA5200Emulator(a5200Row.modelData.id)
                                                }
                                                label: "Remove from Vortex"
                                                onClicked: padActivate()
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: a5200Section.folders.length === 0 ? "No Atari 5200 game folders yet." : "Game folders"
                                    topPadding: 24
                                    color: Theme.textPrimary; font.pixelSize: 21; font.weight: Font.Bold; font.letterSpacing: -0.3
                                }
                                Repeater {
                                    model: a5200Section.folders
                                    delegate: ListRow {
                                        id: a5200FolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56
                                        folder: true

                                        Text {
                                            anchors {
                                                left: parent.left; leftMargin: 34
                                                right: a5200FolderRemove.visible ? a5200FolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: a5200FolderRow.modelData.path + "   ("
                                                  + (a5200FolderRow.modelData.own ? "added here" : a5200FolderRow.modelData.from)
                                                  + (a5200FolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: a5200FolderRow.modelData.missing ? Theme.dangerText
                                                 : a5200FolderRow.modelData.own ? Theme.textPrimary : Theme.textSecondary
                                            font.pixelSize: 16
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        RemoveButton {
                                            id: a5200FolderRemove
                                            visible: a5200FolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeA5200RomFolder(a5200FolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            label: "Stop looking in this folder"
                                            onClicked: padActivate()
                                        }
                                    }
                                }

                                Item { width: 1; height: 14 }

                                PillButton {
                                    readonly property bool padTarget: true
                                    function padActivate() { a5200FolderDialog.open() }
                                    text: "Add Atari 5200 folder"
                                    size: 40
                                    onClicked: padActivate()
                                }

                                FolderDialog {
                                    id: a5200FolderDialog
                                    title: "Folder you keep Atari 5200 ROMs in"
                                    onAccepted: {
                                        if (!settingsRoot.api) return
                                        settingsRoot.api.addA5200RomFolder(String(a5200FolderDialog.selectedFolder))
                                        settingsRoot.switchStatus = "Atari 5200 folder added \u2014 rescanning library\u2026"
                                    }
                                }
                            }

                            // ── Atari 7800: A7800 and RetroArch's ProSystem core,
                            // with a default and a choice per game. The folders are
                            // those of the 7800 games in RetroArch's playlists, plus
                            // the ones added here; A7800 keeps no list of games.
                            Column {
                                id: a7800Section
                                visible: settingsRoot.emuPlatform === "a7800"
                                Layout.fillWidth: true
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.a7800Emulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.a7800RomFolders : []

                                Text {
                                    visible: a7800Section.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No Atari 7800 emulator set up yet. Scan the folder A7800 or RetroArch is in. RetroArch needs its ProSystem core."
                                    color: Theme.textSecondary; font.pixelSize: 16
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: a7800Section.emulators
                                    delegate: ListRow {
                                        id: a7800Row
                                        required property var modelData
                                        width: emulatorsColumn.width

                                        Column {
                                            anchors {
                                                left: parent.left
                                                right: a7800Buttons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: a7800Row.modelData.brand
                                                      + (a7800Row.modelData.version ? "  " + a7800Row.modelData.version : "")
                                                color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (a7800Row.modelData.missing ? "Missing: " : "")
                                                      + (a7800Row.modelData.core ? a7800Row.modelData.core : a7800Row.modelData.exe)
                                                color: a7800Row.modelData.missing ? Theme.dangerText : Theme.textSecondary
                                                font.pixelSize: 14
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: a7800Buttons
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            PillButton {
                                                id: a7800DefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultA7800Emulator(a7800Row.modelData.id)
                                                }
                                                readonly property bool isDefault: a7800Row.modelData.isDefault === true
                                                text: a7800DefaultPill.isDefault ? "Default" : "Make default"
                                                active: a7800DefaultPill.isDefault
                                                size: 38
                                                onClicked: a7800DefaultPill.padActivate()
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            RemoveButton {
                                                id: a7800Remove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeA7800Emulator(a7800Row.modelData.id)
                                                }
                                                label: "Remove from Vortex"
                                                onClicked: padActivate()
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: a7800Section.folders.length === 0 ? "No Atari 7800 game folders yet." : "Game folders"
                                    topPadding: 24
                                    color: Theme.textPrimary; font.pixelSize: 21; font.weight: Font.Bold; font.letterSpacing: -0.3
                                }
                                Repeater {
                                    model: a7800Section.folders
                                    delegate: ListRow {
                                        id: a7800FolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56
                                        folder: true

                                        Text {
                                            anchors {
                                                left: parent.left; leftMargin: 34
                                                right: a7800FolderRemove.visible ? a7800FolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: a7800FolderRow.modelData.path + "   ("
                                                  + (a7800FolderRow.modelData.own ? "added here" : a7800FolderRow.modelData.from)
                                                  + (a7800FolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: a7800FolderRow.modelData.missing ? Theme.dangerText
                                                 : a7800FolderRow.modelData.own ? Theme.textPrimary : Theme.textSecondary
                                            font.pixelSize: 16
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        RemoveButton {
                                            id: a7800FolderRemove
                                            visible: a7800FolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeA7800RomFolder(a7800FolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            label: "Stop looking in this folder"
                                            onClicked: padActivate()
                                        }
                                    }
                                }

                                Item { width: 1; height: 14 }

                                PillButton {
                                    readonly property bool padTarget: true
                                    function padActivate() { a7800FolderDialog.open() }
                                    text: "Add Atari 7800 folder"
                                    size: 40
                                    onClicked: padActivate()
                                }

                                FolderDialog {
                                    id: a7800FolderDialog
                                    title: "Folder you keep Atari 7800 ROMs in"
                                    onAccepted: {
                                        if (!settingsRoot.api) return
                                        settingsRoot.api.addA7800RomFolder(String(a7800FolderDialog.selectedFolder))
                                        settingsRoot.switchStatus = "Atari 7800 folder added \u2014 rescanning library\u2026"
                                    }
                                }
                            }

                            // ── Atari Jaguar: BigPEmu and RetroArch's Virtual Jaguar
                            // core, with a default and a choice per game. The folders
                            // are those of BigPEmu's recent games and of the Jaguar
                            // games in RetroArch's playlists, plus the ones added here.
                            Column {
                                id: jaguarSection
                                visible: settingsRoot.emuPlatform === "jaguar"
                                Layout.fillWidth: true
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.jaguarEmulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.jaguarRomFolders : []

                                Text {
                                    visible: jaguarSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No Atari Jaguar emulator set up yet. Scan the folder BigPEmu or RetroArch is in. RetroArch needs its Virtual Jaguar core."
                                    color: Theme.textSecondary; font.pixelSize: 16
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: jaguarSection.emulators
                                    delegate: ListRow {
                                        id: jaguarRow
                                        required property var modelData
                                        width: emulatorsColumn.width

                                        Column {
                                            anchors {
                                                left: parent.left
                                                right: jaguarButtons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: jaguarRow.modelData.brand
                                                      + (jaguarRow.modelData.version ? "  " + jaguarRow.modelData.version : "")
                                                color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (jaguarRow.modelData.missing ? "Missing: " : "")
                                                      + (jaguarRow.modelData.core ? jaguarRow.modelData.core : jaguarRow.modelData.exe)
                                                color: jaguarRow.modelData.missing ? Theme.dangerText : Theme.textSecondary
                                                font.pixelSize: 14
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: jaguarButtons
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            PillButton {
                                                id: jaguarDefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultJaguarEmulator(jaguarRow.modelData.id)
                                                }
                                                readonly property bool isDefault: jaguarRow.modelData.isDefault === true
                                                text: jaguarDefaultPill.isDefault ? "Default" : "Make default"
                                                active: jaguarDefaultPill.isDefault
                                                size: 38
                                                onClicked: jaguarDefaultPill.padActivate()
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            RemoveButton {
                                                id: jaguarRemove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeJaguarEmulator(jaguarRow.modelData.id)
                                                }
                                                label: "Remove from Vortex"
                                                onClicked: padActivate()
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: jaguarSection.folders.length === 0 ? "No Atari Jaguar game folders yet." : "Game folders"
                                    topPadding: 24
                                    color: Theme.textPrimary; font.pixelSize: 21; font.weight: Font.Bold; font.letterSpacing: -0.3
                                }
                                Repeater {
                                    model: jaguarSection.folders
                                    delegate: ListRow {
                                        id: jaguarFolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56
                                        folder: true

                                        Text {
                                            anchors {
                                                left: parent.left; leftMargin: 34
                                                right: jaguarFolderRemove.visible ? jaguarFolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: jaguarFolderRow.modelData.path + "   ("
                                                  + (jaguarFolderRow.modelData.own ? "added here" : jaguarFolderRow.modelData.from)
                                                  + (jaguarFolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: jaguarFolderRow.modelData.missing ? Theme.dangerText
                                                 : jaguarFolderRow.modelData.own ? Theme.textPrimary : Theme.textSecondary
                                            font.pixelSize: 16
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        RemoveButton {
                                            id: jaguarFolderRemove
                                            visible: jaguarFolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeJaguarRomFolder(jaguarFolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            label: "Stop looking in this folder"
                                            onClicked: padActivate()
                                        }
                                    }
                                }

                                Item { width: 1; height: 14 }

                                PillButton {
                                    readonly property bool padTarget: true
                                    function padActivate() { jaguarFolderDialog.open() }
                                    text: "Add Atari Jaguar folder"
                                    size: 40
                                    onClicked: padActivate()
                                }

                                FolderDialog {
                                    id: jaguarFolderDialog
                                    title: "Folder you keep Atari Jaguar games in"
                                    onAccepted: {
                                        if (!settingsRoot.api) return
                                        settingsRoot.api.addJaguarRomFolder(String(jaguarFolderDialog.selectedFolder))
                                        settingsRoot.switchStatus = "Atari Jaguar folder added \u2014 rescanning library\u2026"
                                    }
                                }
                            }

                            // ── Genesis, Sega 32X and Sega CD: BlastEm, ares, Kega Fusion and
                            // RetroArch's Genesis Plus GX, PicoDrive and BlastEm cores, with
                            // a default for each console and a choice per game. The folders
                            // are those of RetroArch's playlists and ares's recent games,
                            // plus the ones added here.
                            Column {
                                id: genesisSection
                                visible: settingsRoot.emuPlatform === "genesis"
                                Layout.fillWidth: true
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.genesisEmulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.genesisRomFolders : []

                                Text {
                                    visible: genesisSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No Sega emulator set up yet. Scan the folder BlastEm, ares, Kega Fusion or RetroArch is in. RetroArch needs its Genesis Plus GX, PicoDrive or BlastEm core."
                                    color: Theme.textSecondary; font.pixelSize: 16
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: genesisSection.emulators
                                    delegate: ListRow {
                                        id: genesisRow
                                        required property var modelData
                                        width: emulatorsColumn.width

                                        Column {
                                            anchors {
                                                left: parent.left
                                                right: genesisButtons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: genesisRow.modelData.brand
                                                      + (genesisRow.modelData.version ? "  " + genesisRow.modelData.version : "")
                                                color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (genesisRow.modelData.missing ? "Missing: " : "")
                                                      + (genesisRow.modelData.core ? genesisRow.modelData.core : genesisRow.modelData.exe)
                                                color: genesisRow.modelData.missing ? Theme.dangerText : Theme.textSecondary
                                                font.pixelSize: 14
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: genesisButtons
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            // One default per console, for the consoles it plays.
                                            Repeater {
                                                model: genesisRow.modelData.plays
                                                delegate: PillButton {
                                                    id: genesisDefaultPill
                                                    required property string modelData
                                                    readonly property bool padTarget: true
                                                    function padActivate() {
                                                        if (settingsRoot.api)
                                                            settingsRoot.api.setDefaultGenesisEmulator(genesisRow.modelData.id,
                                                                                                  genesisDefaultPill.modelData)
                                                    }
                                                    readonly property string mark: genesisDefaultPill.modelData === "Sega CD" ? "SCD"
                                                                                 : genesisDefaultPill.modelData === "Sega 32X" ? "32X" : "GEN"
                                                    readonly property bool isDefault:
                                                        genesisRow.modelData.defaultFor.indexOf(genesisDefaultPill.modelData) >= 0
                                                    // Three of the long pills would leave the name no room:
                                                    // one that is not the default shows its mark only.
                                                    text: genesisDefaultPill.mark + (genesisDefaultPill.isDefault ? " default" : "")
                                                    active: genesisDefaultPill.isDefault
                                                    size: 38
                                                    onClicked: genesisDefaultPill.padActivate()
                                                    ToolTip.visible: genesisDefaultPill.hovered
                                                    ToolTip.delay: 400
                                                    ToolTip.text: genesisDefaultPill.isDefault
                                                                  ? "The emulator " + genesisDefaultPill.modelData + " games start in"
                                                                  : "Make this the default for " + genesisDefaultPill.modelData + " games"
                                                }
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            RemoveButton {
                                                id: genesisRemove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeGenesisEmulator(genesisRow.modelData.id)
                                                }
                                                label: "Remove from Vortex"
                                                onClicked: padActivate()
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: genesisSection.folders.length === 0 ? "No Genesis, 32X or Sega CD game folders yet." : "Game folders"
                                    topPadding: 24
                                    color: Theme.textPrimary; font.pixelSize: 21; font.weight: Font.Bold; font.letterSpacing: -0.3
                                }
                                Repeater {
                                    model: genesisSection.folders
                                    delegate: ListRow {
                                        id: genesisFolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56
                                        folder: true

                                        Text {
                                            anchors {
                                                left: parent.left; leftMargin: 34
                                                right: genesisFolderRemove.visible ? genesisFolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: genesisFolderRow.modelData.path + "   ("
                                                  + (genesisFolderRow.modelData.own ? "added here" : genesisFolderRow.modelData.from)
                                                  + (genesisFolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: genesisFolderRow.modelData.missing ? Theme.dangerText
                                                 : genesisFolderRow.modelData.own ? Theme.textPrimary : Theme.textSecondary
                                            font.pixelSize: 16
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        RemoveButton {
                                            id: genesisFolderRemove
                                            visible: genesisFolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeGenesisRomFolder(genesisFolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            label: "Stop looking in this folder"
                                            onClicked: padActivate()
                                        }
                                    }
                                }

                                Item { width: 1; height: 14 }

                                PillButton {
                                    readonly property bool padTarget: true
                                    function padActivate() { genesisFolderDialog.open() }
                                    text: "Add Sega folder"
                                    size: 40
                                    onClicked: padActivate()
                                }

                                FolderDialog {
                                    id: genesisFolderDialog
                                    title: "Folder you keep Genesis, 32X or Sega CD games in"
                                    onAccepted: {
                                        if (!settingsRoot.api) return
                                        settingsRoot.api.addGenesisRomFolder(String(genesisFolderDialog.selectedFolder))
                                        settingsRoot.switchStatus = "Sega folder added \u2014 rescanning library\u2026"
                                    }
                                }
                            }

                            // ── Saturn: Ymir, YabaSanshiro, Mednafen and RetroArch's Beetle
                            // Saturn, YabaSanshiro, Yabause and Kronos cores, with a
                            // default and a choice per game. The folders are those of
                            // RetroArch's playlists and Ymir's recent discs, plus the ones
                            // added here.
                            Column {
                                id: saturnSection
                                visible: settingsRoot.emuPlatform === "saturn"
                                Layout.fillWidth: true
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.saturnEmulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.saturnRomFolders : []

                                Text {
                                    visible: saturnSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No Saturn emulator set up yet. Scan the folder Ymir, YabaSanshiro, Mednafen or RetroArch is in. RetroArch needs its Beetle Saturn, YabaSanshiro, Yabause or Kronos core."
                                    color: Theme.textSecondary; font.pixelSize: 16
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: saturnSection.emulators
                                    delegate: ListRow {
                                        id: saturnRow
                                        required property var modelData
                                        width: emulatorsColumn.width

                                        Column {
                                            anchors {
                                                left: parent.left
                                                right: saturnButtons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: saturnRow.modelData.brand
                                                      + (saturnRow.modelData.version ? "  " + saturnRow.modelData.version : "")
                                                color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (saturnRow.modelData.missing ? "Missing: " : "")
                                                      + (saturnRow.modelData.core ? saturnRow.modelData.core : saturnRow.modelData.exe)
                                                color: saturnRow.modelData.missing ? Theme.dangerText : Theme.textSecondary
                                                font.pixelSize: 14
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: saturnButtons
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            PillButton {
                                                id: saturnDefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultSaturnEmulator(saturnRow.modelData.id)
                                                }
                                                readonly property bool isDefault: saturnRow.modelData.isDefault === true
                                                text: saturnDefaultPill.isDefault ? "Default" : "Make default"
                                                active: saturnDefaultPill.isDefault
                                                size: 38
                                                onClicked: saturnDefaultPill.padActivate()
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            RemoveButton {
                                                id: saturnRemove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeSaturnEmulator(saturnRow.modelData.id)
                                                }
                                                label: "Remove from Vortex"
                                                onClicked: padActivate()
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: saturnSection.folders.length === 0 ? "No Saturn game folders yet." : "Game folders"
                                    topPadding: 24
                                    color: Theme.textPrimary; font.pixelSize: 21; font.weight: Font.Bold; font.letterSpacing: -0.3
                                }
                                Repeater {
                                    model: saturnSection.folders
                                    delegate: ListRow {
                                        id: saturnFolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56
                                        folder: true

                                        Text {
                                            anchors {
                                                left: parent.left; leftMargin: 34
                                                right: saturnFolderRemove.visible ? saturnFolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: saturnFolderRow.modelData.path + "   ("
                                                  + (saturnFolderRow.modelData.own ? "added here" : saturnFolderRow.modelData.from)
                                                  + (saturnFolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: saturnFolderRow.modelData.missing ? Theme.dangerText
                                                 : saturnFolderRow.modelData.own ? Theme.textPrimary : Theme.textSecondary
                                            font.pixelSize: 16
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        RemoveButton {
                                            id: saturnFolderRemove
                                            visible: saturnFolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeSaturnRomFolder(saturnFolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            label: "Stop looking in this folder"
                                            onClicked: padActivate()
                                        }
                                    }
                                }

                                Item { width: 1; height: 14 }

                                PillButton {
                                    readonly property bool padTarget: true
                                    function padActivate() { saturnFolderDialog.open() }
                                    text: "Add Saturn folder"
                                    size: 40
                                    onClicked: padActivate()
                                }

                                FolderDialog {
                                    id: saturnFolderDialog
                                    title: "Folder you keep Saturn discs in"
                                    onAccepted: {
                                        if (!settingsRoot.api) return
                                        settingsRoot.api.addSaturnRomFolder(String(saturnFolderDialog.selectedFolder))
                                        settingsRoot.switchStatus = "Saturn folder added \u2014 rescanning library\u2026"
                                    }
                                }
                            }

                            // ── Dreamcast: Flycast and RetroArch's Flycast core, with a
                            // default and a choice per game. The folders are Flycast's own
                            // game folders and those of RetroArch's playlists, plus the
                            // ones added here.
                            Column {
                                id: dreamcastSection
                                visible: settingsRoot.emuPlatform === "dreamcast"
                                Layout.fillWidth: true
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.dreamcastEmulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.dreamcastRomFolders : []

                                Text {
                                    visible: dreamcastSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No Dreamcast emulator set up yet. Scan the folder Flycast or RetroArch is in. RetroArch needs its Flycast core."
                                    color: Theme.textSecondary; font.pixelSize: 16
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: dreamcastSection.emulators
                                    delegate: ListRow {
                                        id: dreamcastRow
                                        required property var modelData
                                        width: emulatorsColumn.width

                                        Column {
                                            anchors {
                                                left: parent.left
                                                right: dreamcastButtons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: dreamcastRow.modelData.brand
                                                      + (dreamcastRow.modelData.version ? "  " + dreamcastRow.modelData.version : "")
                                                color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (dreamcastRow.modelData.missing ? "Missing: " : "")
                                                      + (dreamcastRow.modelData.core ? dreamcastRow.modelData.core : dreamcastRow.modelData.exe)
                                                color: dreamcastRow.modelData.missing ? Theme.dangerText : Theme.textSecondary
                                                font.pixelSize: 14
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: dreamcastButtons
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            PillButton {
                                                id: dreamcastDefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultDreamcastEmulator(dreamcastRow.modelData.id)
                                                }
                                                readonly property bool isDefault: dreamcastRow.modelData.isDefault === true
                                                text: dreamcastDefaultPill.isDefault ? "Default" : "Make default"
                                                active: dreamcastDefaultPill.isDefault
                                                size: 38
                                                onClicked: dreamcastDefaultPill.padActivate()
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            RemoveButton {
                                                id: dreamcastRemove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeDreamcastEmulator(dreamcastRow.modelData.id)
                                                }
                                                label: "Remove from Vortex"
                                                onClicked: padActivate()
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: dreamcastSection.folders.length === 0 ? "No Dreamcast game folders yet." : "Game folders"
                                    topPadding: 24
                                    color: Theme.textPrimary; font.pixelSize: 21; font.weight: Font.Bold; font.letterSpacing: -0.3
                                }
                                Repeater {
                                    model: dreamcastSection.folders
                                    delegate: ListRow {
                                        id: dreamcastFolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56
                                        folder: true

                                        Text {
                                            anchors {
                                                left: parent.left; leftMargin: 34
                                                right: dreamcastFolderRemove.visible ? dreamcastFolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: dreamcastFolderRow.modelData.path + "   ("
                                                  + (dreamcastFolderRow.modelData.own ? "added here" : dreamcastFolderRow.modelData.from)
                                                  + (dreamcastFolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: dreamcastFolderRow.modelData.missing ? Theme.dangerText
                                                 : dreamcastFolderRow.modelData.own ? Theme.textPrimary : Theme.textSecondary
                                            font.pixelSize: 16
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        RemoveButton {
                                            id: dreamcastFolderRemove
                                            visible: dreamcastFolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeDreamcastRomFolder(dreamcastFolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            label: "Stop looking in this folder"
                                            onClicked: padActivate()
                                        }
                                    }
                                }

                                Item { width: 1; height: 14 }

                                PillButton {
                                    readonly property bool padTarget: true
                                    function padActivate() { dreamcastFolderDialog.open() }
                                    text: "Add Dreamcast folder"
                                    size: 40
                                    onClicked: padActivate()
                                }

                                FolderDialog {
                                    id: dreamcastFolderDialog
                                    title: "Folder you keep Dreamcast discs in"
                                    onAccepted: {
                                        if (!settingsRoot.api) return
                                        settingsRoot.api.addDreamcastRomFolder(String(dreamcastFolderDialog.selectedFolder))
                                        settingsRoot.switchStatus = "Dreamcast folder added \u2014 rescanning library\u2026"
                                    }
                                }
                            }

                            // ── Philips CD-i: openCDi and RetroArch's SAME CDi and CDi 2015
                            // cores, with a default and a choice per game. The folders are
                            // those of openCDi's recent discs and RetroArch's playlists,
                            // plus the ones added here.
                            Column {
                                id: cdiSection
                                visible: settingsRoot.emuPlatform === "cdi"
                                Layout.fillWidth: true
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.cdiEmulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.cdiRomFolders : []

                                Text {
                                    visible: cdiSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No CD-i emulator set up yet. Scan the folder openCDi or RetroArch is in. RetroArch needs its SAME CDi or CDi 2015 core."
                                    color: Theme.textSecondary; font.pixelSize: 16
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: cdiSection.emulators
                                    delegate: ListRow {
                                        id: cdiRow
                                        required property var modelData
                                        width: emulatorsColumn.width

                                        Column {
                                            anchors {
                                                left: parent.left
                                                right: cdiButtons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: cdiRow.modelData.brand
                                                      + (cdiRow.modelData.version ? "  " + cdiRow.modelData.version : "")
                                                color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (cdiRow.modelData.missing ? "Missing: " : "")
                                                      + (cdiRow.modelData.core ? cdiRow.modelData.core : cdiRow.modelData.exe)
                                                color: cdiRow.modelData.missing ? Theme.dangerText : Theme.textSecondary
                                                font.pixelSize: 14
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: cdiButtons
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            PillButton {
                                                id: cdiDefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultCdiEmulator(cdiRow.modelData.id)
                                                }
                                                readonly property bool isDefault: cdiRow.modelData.isDefault === true
                                                text: cdiDefaultPill.isDefault ? "Default" : "Make default"
                                                active: cdiDefaultPill.isDefault
                                                size: 38
                                                onClicked: cdiDefaultPill.padActivate()
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            RemoveButton {
                                                id: cdiRemove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeCdiEmulator(cdiRow.modelData.id)
                                                }
                                                label: "Remove from Vortex"
                                                onClicked: padActivate()
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: cdiSection.folders.length === 0 ? "No CD-i game folders yet." : "Game folders"
                                    topPadding: 24
                                    color: Theme.textPrimary; font.pixelSize: 21; font.weight: Font.Bold; font.letterSpacing: -0.3
                                }
                                Repeater {
                                    model: cdiSection.folders
                                    delegate: ListRow {
                                        id: cdiFolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56
                                        folder: true

                                        Text {
                                            anchors {
                                                left: parent.left; leftMargin: 34
                                                right: cdiFolderRemove.visible ? cdiFolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: cdiFolderRow.modelData.path + "   ("
                                                  + (cdiFolderRow.modelData.own ? "added here" : cdiFolderRow.modelData.from)
                                                  + (cdiFolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: cdiFolderRow.modelData.missing ? Theme.dangerText
                                                 : cdiFolderRow.modelData.own ? Theme.textPrimary : Theme.textSecondary
                                            font.pixelSize: 16
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        RemoveButton {
                                            id: cdiFolderRemove
                                            visible: cdiFolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeCdiRomFolder(cdiFolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            label: "Stop looking in this folder"
                                            onClicked: padActivate()
                                        }
                                    }
                                }

                                Item { width: 1; height: 14 }

                                PillButton {
                                    readonly property bool padTarget: true
                                    function padActivate() { cdiFolderDialog.open() }
                                    text: "Add CD-I folder"
                                    size: 40
                                    onClicked: padActivate()
                                }

                                FolderDialog {
                                    id: cdiFolderDialog
                                    title: "Folder you keep CD-i discs in"
                                    onAccepted: {
                                        if (!settingsRoot.api) return
                                        settingsRoot.api.addCdiRomFolder(String(cdiFolderDialog.selectedFolder))
                                        settingsRoot.switchStatus = "CD-i folder added \u2014 rescanning library\u2026"
                                    }
                                }
                            }

                            // ── Game Boy, GBC and GBA: mGBA, SameBoy, Mesen and RetroArch's
                            // mGBA and SameBoy cores, with two defaults (GB/GBC games and
                            // GBA games; SameBoy plays no GBA game) and a choice per game.
                            // The folders are those of mGBA's and Mesen's recent files
                            // and RetroArch's playlists, plus the ones added here.
                            Column {
                                id: gbSection
                                visible: settingsRoot.emuPlatform === "gb"
                                Layout.fillWidth: true
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.gbEmulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.gbRomFolders : []

                                Text {
                                    visible: gbSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No Game Boy emulator set up yet. Scan the folder mGBA, SameBoy, Mesen or RetroArch is in. RetroArch needs its mGBA or SameBoy core."
                                    color: Theme.textSecondary; font.pixelSize: 16
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: gbSection.emulators
                                    delegate: ListRow {
                                        id: gbRow
                                        required property var modelData
                                        width: emulatorsColumn.width

                                        Column {
                                            anchors {
                                                left: parent.left
                                                right: gbButtons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: gbRow.modelData.brand
                                                      + (gbRow.modelData.version ? "  " + gbRow.modelData.version : "")
                                                color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (gbRow.modelData.missing ? "Missing: " : "")
                                                      + (gbRow.modelData.core ? gbRow.modelData.core : gbRow.modelData.exe)
                                                color: gbRow.modelData.missing ? Theme.dangerText : Theme.textSecondary
                                                font.pixelSize: 14
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: gbButtons
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            // One default for GB and GBC games, one for GBA
                                            // games; SameBoy has only the first.
                                            Repeater {
                                                model: gbRow.modelData.playsGba ? ["GB", "GBA"] : ["GB"]
                                                delegate: PillButton {
                                                    id: gbDefaultPill
                                                    required property string modelData
                                                    readonly property bool padTarget: true
                                                    function padActivate() {
                                                        if (settingsRoot.api)
                                                            settingsRoot.api.setDefaultGbEmulator(gbRow.modelData.id,
                                                                                                  gbDefaultPill.modelData)
                                                    }
                                                    readonly property bool isDefault: gbDefaultPill.modelData === "GBA"
                                                                                      ? gbRow.modelData.isDefaultGba === true
                                                                                      : gbRow.modelData.isDefaultGb === true
                                                    text: gbDefaultPill.modelData + (gbDefaultPill.isDefault ? " default" : ": make default")
                                                    active: gbDefaultPill.isDefault
                                                    size: 38
                                                    onClicked: gbDefaultPill.padActivate()
                                                    ToolTip.visible: gbDefaultPill.hovered
                                                    ToolTip.delay: 400
                                                    ToolTip.text: gbDefaultPill.modelData === "GBA"
                                                                  ? "The emulator Game Boy Advance games start in"
                                                                  : "The emulator Game Boy and Game Boy Color games start in"
                                                }
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            RemoveButton {
                                                id: gbRemove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeGbEmulator(gbRow.modelData.id)
                                                }
                                                label: "Remove from Vortex"
                                                onClicked: padActivate()
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: gbSection.folders.length === 0 ? "No Game Boy or GBA game folders yet." : "Game folders"
                                    topPadding: 24
                                    color: Theme.textPrimary; font.pixelSize: 21; font.weight: Font.Bold; font.letterSpacing: -0.3
                                }
                                Repeater {
                                    model: gbSection.folders
                                    delegate: ListRow {
                                        id: gbFolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56
                                        folder: true

                                        Text {
                                            anchors {
                                                left: parent.left; leftMargin: 34
                                                right: gbFolderRemove.visible ? gbFolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: gbFolderRow.modelData.path + "   ("
                                                  + (gbFolderRow.modelData.own ? "added here" : gbFolderRow.modelData.from)
                                                  + (gbFolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: gbFolderRow.modelData.missing ? Theme.dangerText
                                                 : gbFolderRow.modelData.own ? Theme.textPrimary : Theme.textSecondary
                                            font.pixelSize: 16
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        RemoveButton {
                                            id: gbFolderRemove
                                            visible: gbFolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeGbRomFolder(gbFolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            label: "Stop looking in this folder"
                                            onClicked: padActivate()
                                        }
                                    }
                                }

                                Item { width: 1; height: 14 }

                                PillButton {
                                    readonly property bool padTarget: true
                                    function padActivate() { gbFolderDialog.open() }
                                    text: "Add Game Boy folder"
                                    size: 40
                                    onClicked: padActivate()
                                }

                                FolderDialog {
                                    id: gbFolderDialog
                                    title: "Folder you keep Game Boy, GBC or GBA ROMs in"
                                    onAccepted: {
                                        if (!settingsRoot.api) return
                                        settingsRoot.api.addGbRomFolder(String(gbFolderDialog.selectedFolder))
                                        settingsRoot.switchStatus = "Game Boy folder added \u2014 rescanning library\u2026"
                                    }
                                }
                            }

                            // ── PlayStation: DuckStation and RetroArch's PS1 cores,
                            // with a default and a choice per game like the PS2 ones.
                            // The folders are the ones DuckStation lists and
                            // RetroArch's playlists point at, plus the ones added here.
                            Column {
                                id: ps1Section
                                visible: settingsRoot.emuPlatform === "ps1"
                                Layout.fillWidth: true
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.ps1Emulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.ps1RomFolders : []

                                Text {
                                    visible: ps1Section.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No PS1 emulator set up yet. Scan the folder DuckStation or RetroArch is in. RetroArch needs its Beetle PSX HW, Beetle PSX, SwanStation or PCSX ReARMed core."
                                    color: Theme.textSecondary; font.pixelSize: 16
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: ps1Section.emulators
                                    delegate: ListRow {
                                        id: ps1Row
                                        required property var modelData
                                        width: emulatorsColumn.width

                                        Column {
                                            anchors {
                                                left: parent.left
                                                right: ps1Buttons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: ps1Row.modelData.brand
                                                      + (ps1Row.modelData.version ? "  " + ps1Row.modelData.version : "")
                                                color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (ps1Row.modelData.missing ? "Missing: " : "")
                                                      + (ps1Row.modelData.core ? ps1Row.modelData.core : ps1Row.modelData.exe)
                                                color: ps1Row.modelData.missing ? Theme.dangerText : Theme.textSecondary
                                                font.pixelSize: 14
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: ps1Buttons
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            PillButton {
                                                id: ps1DefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultPs1Emulator(ps1Row.modelData.id)
                                                }
                                                readonly property bool isDefault: ps1Row.modelData.isDefault === true
                                                text: ps1DefaultPill.isDefault ? "Default" : "Make default"
                                                active: ps1DefaultPill.isDefault
                                                size: 38
                                                onClicked: ps1DefaultPill.padActivate()
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            RemoveButton {
                                                id: ps1Remove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removePs1Emulator(ps1Row.modelData.id)
                                                }
                                                label: "Remove from Vortex"
                                                onClicked: padActivate()
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: ps1Section.folders.length === 0 ? "No PS1 game folders yet." : "Game folders"
                                    topPadding: 24
                                    color: Theme.textPrimary; font.pixelSize: 21; font.weight: Font.Bold; font.letterSpacing: -0.3
                                }
                                Repeater {
                                    model: ps1Section.folders
                                    delegate: ListRow {
                                        id: ps1FolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56
                                        folder: true

                                        Text {
                                            anchors {
                                                left: parent.left; leftMargin: 34
                                                right: ps1FolderRemove.visible ? ps1FolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: ps1FolderRow.modelData.path + "   ("
                                                  + (ps1FolderRow.modelData.own ? "added here" : ps1FolderRow.modelData.from)
                                                  + (ps1FolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: ps1FolderRow.modelData.missing ? Theme.dangerText
                                                 : ps1FolderRow.modelData.own ? Theme.textPrimary : Theme.textSecondary
                                            font.pixelSize: 16
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        RemoveButton {
                                            id: ps1FolderRemove
                                            visible: ps1FolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removePs1RomFolder(ps1FolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            label: "Stop looking in this folder"
                                            onClicked: padActivate()
                                        }
                                    }
                                }

                                Item { width: 1; height: 14 }

                                PillButton {
                                    readonly property bool padTarget: true
                                    function padActivate() { ps1FolderDialog.open() }
                                    text: "Add PS1 folder"
                                    size: 40
                                    onClicked: padActivate()
                                }

                                FolderDialog {
                                    id: ps1FolderDialog
                                    title: "Folder you keep PS1 disc images in"
                                    onAccepted: {
                                        if (!settingsRoot.api) return
                                        settingsRoot.api.addPs1RomFolder(String(ps1FolderDialog.selectedFolder))
                                        settingsRoot.switchStatus = "PS1 folder added \u2014 rescanning library\u2026"
                                    }
                                }
                            }


                            // ── PlayStation Portable: PPSSPP and RetroArch's PPSSPP
                            // core, with a default and a choice per game like the PS1
                            // ones. The folders are the ones PPSSPP lists and
                            // RetroArch's playlists point at, plus the ones added here.
                            Column {
                                id: pspSection
                                visible: settingsRoot.emuPlatform === "psp"
                                Layout.fillWidth: true
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.pspEmulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.pspRomFolders : []

                                Text {
                                    visible: pspSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No PSP emulator set up yet. Scan the folder PPSSPP or RetroArch is in. RetroArch needs its PPSSPP core."
                                    color: Theme.textSecondary; font.pixelSize: 16
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: pspSection.emulators
                                    delegate: ListRow {
                                        id: pspRow
                                        required property var modelData
                                        width: emulatorsColumn.width

                                        Column {
                                            anchors {
                                                left: parent.left
                                                right: pspButtons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: pspRow.modelData.brand
                                                      + (pspRow.modelData.version ? "  " + pspRow.modelData.version : "")
                                                color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (pspRow.modelData.missing ? "Missing: " : "")
                                                      + (pspRow.modelData.core ? pspRow.modelData.core : pspRow.modelData.exe)
                                                color: pspRow.modelData.missing ? Theme.dangerText : Theme.textSecondary
                                                font.pixelSize: 14
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: pspButtons
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            PillButton {
                                                id: pspDefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultPspEmulator(pspRow.modelData.id)
                                                }
                                                readonly property bool isDefault: pspRow.modelData.isDefault === true
                                                text: pspDefaultPill.isDefault ? "Default" : "Make default"
                                                active: pspDefaultPill.isDefault
                                                size: 38
                                                onClicked: pspDefaultPill.padActivate()
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            RemoveButton {
                                                id: pspRemove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removePspEmulator(pspRow.modelData.id)
                                                }
                                                label: "Remove from Vortex"
                                                onClicked: padActivate()
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: pspSection.folders.length === 0 ? "No PSP game folders yet." : "Game folders"
                                    topPadding: 24
                                    color: Theme.textPrimary; font.pixelSize: 21; font.weight: Font.Bold; font.letterSpacing: -0.3
                                }
                                Repeater {
                                    model: pspSection.folders
                                    delegate: ListRow {
                                        id: pspFolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56
                                        folder: true

                                        Text {
                                            anchors {
                                                left: parent.left; leftMargin: 34
                                                right: pspFolderRemove.visible ? pspFolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: pspFolderRow.modelData.path + "   ("
                                                  + (pspFolderRow.modelData.own ? "added here" : pspFolderRow.modelData.from)
                                                  + (pspFolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: pspFolderRow.modelData.missing ? Theme.dangerText
                                                 : pspFolderRow.modelData.own ? Theme.textPrimary : Theme.textSecondary
                                            font.pixelSize: 16
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        RemoveButton {
                                            id: pspFolderRemove
                                            visible: pspFolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removePspRomFolder(pspFolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            label: "Stop looking in this folder"
                                            onClicked: padActivate()
                                        }
                                    }
                                }

                                Item { width: 1; height: 14 }

                                PillButton {
                                    readonly property bool padTarget: true
                                    function padActivate() { pspFolderDialog.open() }
                                    text: "Add PSP folder"
                                    size: 40
                                    onClicked: padActivate()
                                }

                                FolderDialog {
                                    id: pspFolderDialog
                                    title: "Folder you keep PSP games in"
                                    onAccepted: {
                                        if (!settingsRoot.api) return
                                        settingsRoot.api.addPspRomFolder(String(pspFolderDialog.selectedFolder))
                                        settingsRoot.switchStatus = "PSP folder added \u2014 rescanning library\u2026"
                                    }
                                }
                            }


                            // ── PlayStation 2: PCSX2 and RetroArch's PS2 core, with
                            // a default and a choice per game like the DS ones.
                            // The folders are the ones PCSX2 lists and RetroArch's
                            // playlists point at, plus the ones added here.
                            Column {
                                id: ps2Section
                                visible: settingsRoot.emuPlatform === "ps2"
                                Layout.fillWidth: true
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.ps2Emulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.ps2RomFolders : []

                                Text {
                                    visible: ps2Section.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No PS2 emulator set up yet. Scan the folder PCSX2 or RetroArch is in. RetroArch needs its LRPS2 core."
                                    color: Theme.textSecondary; font.pixelSize: 16
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: ps2Section.emulators
                                    delegate: ListRow {
                                        id: ps2Row
                                        required property var modelData
                                        width: emulatorsColumn.width

                                        Column {
                                            anchors {
                                                left: parent.left
                                                right: ps2Buttons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: ps2Row.modelData.brand
                                                      + (ps2Row.modelData.version ? "  " + ps2Row.modelData.version : "")
                                                color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (ps2Row.modelData.missing ? "Missing: " : "")
                                                      + (ps2Row.modelData.core ? ps2Row.modelData.core : ps2Row.modelData.exe)
                                                color: ps2Row.modelData.missing ? Theme.dangerText : Theme.textSecondary
                                                font.pixelSize: 14
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: ps2Buttons
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            PillButton {
                                                id: ps2DefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultPs2Emulator(ps2Row.modelData.id)
                                                }
                                                readonly property bool isDefault: ps2Row.modelData.isDefault === true
                                                text: ps2DefaultPill.isDefault ? "Default" : "Make default"
                                                active: ps2DefaultPill.isDefault
                                                size: 38
                                                onClicked: ps2DefaultPill.padActivate()
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            RemoveButton {
                                                id: ps2Remove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removePs2Emulator(ps2Row.modelData.id)
                                                }
                                                label: "Remove from Vortex"
                                                onClicked: padActivate()
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: ps2Section.folders.length === 0 ? "No PS2 game folders yet." : "Game folders"
                                    topPadding: 24
                                    color: Theme.textPrimary; font.pixelSize: 21; font.weight: Font.Bold; font.letterSpacing: -0.3
                                }
                                Repeater {
                                    model: ps2Section.folders
                                    delegate: ListRow {
                                        id: ps2FolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56
                                        folder: true

                                        Text {
                                            anchors {
                                                left: parent.left; leftMargin: 34
                                                right: ps2FolderRemove.visible ? ps2FolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: ps2FolderRow.modelData.path + "   ("
                                                  + (ps2FolderRow.modelData.own ? "added here" : ps2FolderRow.modelData.from)
                                                  + (ps2FolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: ps2FolderRow.modelData.missing ? Theme.dangerText
                                                 : ps2FolderRow.modelData.own ? Theme.textPrimary : Theme.textSecondary
                                            font.pixelSize: 16
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        RemoveButton {
                                            id: ps2FolderRemove
                                            visible: ps2FolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removePs2RomFolder(ps2FolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            label: "Stop looking in this folder"
                                            onClicked: padActivate()
                                        }
                                    }
                                }

                                Item { width: 1; height: 14 }

                                PillButton {
                                    readonly property bool padTarget: true
                                    function padActivate() { ps2FolderDialog.open() }
                                    text: "Add PS2 folder"
                                    size: 40
                                    onClicked: padActivate()
                                }

                                FolderDialog {
                                    id: ps2FolderDialog
                                    title: "Folder you keep PS2 disc images in"
                                    onAccepted: {
                                        if (!settingsRoot.api) return
                                        settingsRoot.api.addPs2RomFolder(String(ps2FolderDialog.selectedFolder))
                                        settingsRoot.switchStatus = "PS2 folder added \u2014 rescanning library\u2026"
                                    }
                                }
                            }

                            // ── GameCube: Dolphin and RetroArch's Dolphin core, with
                            // a default and a choice per game like the other consoles.
                            // The folders are the ones Dolphin lists and RetroArch's
                            // playlists point at, plus the ones added here.
                            Column {
                                id: gcSection
                                visible: settingsRoot.emuPlatform === "gc"
                                Layout.fillWidth: true
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.gcEmulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.gcRomFolders : []

                                Text {
                                    visible: gcSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No GameCube emulator set up yet. Scan the folder Dolphin or RetroArch is in. RetroArch needs its Dolphin core."
                                    color: Theme.textSecondary; font.pixelSize: 16
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: gcSection.emulators
                                    delegate: ListRow {
                                        id: gcRow
                                        required property var modelData
                                        width: emulatorsColumn.width

                                        Column {
                                            anchors {
                                                left: parent.left
                                                right: gcButtons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: gcRow.modelData.brand
                                                      + (gcRow.modelData.version ? "  " + gcRow.modelData.version : "")
                                                color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (gcRow.modelData.missing ? "Missing: "
                                                       : gcRow.modelData.coreFilesMissing
                                                         ? "Needs Dolphin's Sys folder in system\\dolphin-emu: " : "")
                                                      + (gcRow.modelData.core ? gcRow.modelData.core : gcRow.modelData.exe)
                                                color: gcRow.modelData.missing || gcRow.modelData.coreFilesMissing
                                                       ? Theme.dangerText : Theme.textSecondary
                                                font.pixelSize: 14
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: gcButtons
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            PillButton {
                                                id: gcDefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultGcEmulator(gcRow.modelData.id)
                                                }
                                                readonly property bool isDefault: gcRow.modelData.isDefault === true
                                                text: gcDefaultPill.isDefault ? "Default" : "Make default"
                                                active: gcDefaultPill.isDefault
                                                size: 38
                                                onClicked: gcDefaultPill.padActivate()
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            RemoveButton {
                                                id: gcRemove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeGcEmulator(gcRow.modelData.id)
                                                }
                                                label: "Remove from Vortex"
                                                onClicked: padActivate()
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: gcSection.folders.length === 0 ? "No GameCube game folders yet." : "Game folders"
                                    topPadding: 24
                                    color: Theme.textPrimary; font.pixelSize: 21; font.weight: Font.Bold; font.letterSpacing: -0.3
                                }
                                Repeater {
                                    model: gcSection.folders
                                    delegate: ListRow {
                                        id: gcFolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56
                                        folder: true

                                        Text {
                                            anchors {
                                                left: parent.left; leftMargin: 34
                                                right: gcFolderRemove.visible ? gcFolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: gcFolderRow.modelData.path + "   ("
                                                  + (gcFolderRow.modelData.own ? "added here" : gcFolderRow.modelData.from)
                                                  + (gcFolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: gcFolderRow.modelData.missing ? Theme.dangerText
                                                 : gcFolderRow.modelData.own ? Theme.textPrimary : Theme.textSecondary
                                            font.pixelSize: 16
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        RemoveButton {
                                            id: gcFolderRemove
                                            visible: gcFolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeGcRomFolder(gcFolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            label: "Stop looking in this folder"
                                            onClicked: padActivate()
                                        }
                                    }
                                }

                                Item { width: 1; height: 14 }

                                PillButton {
                                    readonly property bool padTarget: true
                                    function padActivate() { gcFolderDialog.open() }
                                    text: "Add Gamecube folder"
                                    size: 40
                                    onClicked: padActivate()
                                }

                                FolderDialog {
                                    id: gcFolderDialog
                                    title: "Folder you keep GameCube disc images in"
                                    onAccepted: {
                                        if (!settingsRoot.api) return
                                        settingsRoot.api.addGcRomFolder(String(gcFolderDialog.selectedFolder))
                                        settingsRoot.switchStatus = "GameCube folder added \u2014 rescanning library\u2026"
                                    }
                                }
                            }

                            // ── Wii: Dolphin, the one emulator Vortex starts Wii games
                            // in. The folders are the ones Dolphin lists plus the ones
                            // added here.
                            Column {
                                id: wiiSection
                                visible: settingsRoot.emuPlatform === "wii"
                                Layout.fillWidth: true
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.wiiEmulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.wiiRomFolders : []

                                Text {
                                    visible: wiiSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "Dolphin is not set up yet. Scan the folder it is in, or add Dolphin.exe."
                                    color: Theme.textSecondary; font.pixelSize: 16
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: wiiSection.emulators
                                    delegate: ListRow {
                                        id: wiiRow
                                        required property var modelData
                                        width: emulatorsColumn.width

                                        Column {
                                            anchors {
                                                left: parent.left
                                                right: wiiButtons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: wiiRow.modelData.brand
                                                      + (wiiRow.modelData.version ? "  " + wiiRow.modelData.version : "")
                                                color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (wiiRow.modelData.missing ? "Missing: " : "")
                                                      + wiiRow.modelData.exe
                                                color: wiiRow.modelData.missing ? Theme.dangerText : Theme.textSecondary
                                                font.pixelSize: 14
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: wiiButtons
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            PillButton {
                                                id: wiiDefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultWiiEmulator(wiiRow.modelData.id)
                                                }
                                                readonly property bool isDefault: wiiRow.modelData.isDefault === true
                                                text: wiiDefaultPill.isDefault ? "Default" : "Make default"
                                                active: wiiDefaultPill.isDefault
                                                size: 38
                                                onClicked: wiiDefaultPill.padActivate()
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            RemoveButton {
                                                id: wiiRemove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeWiiEmulator(wiiRow.modelData.id)
                                                }
                                                label: "Remove from Vortex"
                                                onClicked: padActivate()
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: wiiSection.folders.length === 0 ? "No Wii game folders yet." : "Game folders"
                                    topPadding: 24
                                    color: Theme.textPrimary; font.pixelSize: 21; font.weight: Font.Bold; font.letterSpacing: -0.3
                                }
                                Repeater {
                                    model: wiiSection.folders
                                    delegate: ListRow {
                                        id: wiiFolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56
                                        folder: true

                                        Text {
                                            anchors {
                                                left: parent.left; leftMargin: 34
                                                right: wiiFolderRemove.visible ? wiiFolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: wiiFolderRow.modelData.path + "   ("
                                                  + (wiiFolderRow.modelData.own ? "added here" : wiiFolderRow.modelData.from)
                                                  + (wiiFolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: wiiFolderRow.modelData.missing ? Theme.dangerText
                                                 : wiiFolderRow.modelData.own ? Theme.textPrimary : Theme.textSecondary
                                            font.pixelSize: 16
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        RemoveButton {
                                            id: wiiFolderRemove
                                            visible: wiiFolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeWiiRomFolder(wiiFolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            label: "Stop looking in this folder"
                                            onClicked: padActivate()
                                        }
                                    }
                                }

                                Item { width: 1; height: 14 }

                                PillButton {
                                    readonly property bool padTarget: true
                                    function padActivate() { wiiFolderDialog.open() }
                                    text: "Add Wii folder"
                                    size: 40
                                    onClicked: padActivate()
                                }

                                FolderDialog {
                                    id: wiiFolderDialog
                                    title: "Folder you keep Wii disc images in"
                                    onAccepted: {
                                        if (!settingsRoot.api) return
                                        settingsRoot.api.addWiiRomFolder(String(wiiFolderDialog.selectedFolder))
                                        settingsRoot.switchStatus = "Wii folder added \u2014 rescanning library\u2026"
                                    }
                                }
                            }

                            // ── Wii U: Cemu, the one emulator Vortex starts Wii U games
                            // in. The folders are the ones Cemu lists, the games
                            // installed to its storage, plus the ones added here.
                            Column {
                                id: wiiuSection
                                visible: settingsRoot.emuPlatform === "wiiu"
                                Layout.fillWidth: true
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.wiiuEmulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.wiiuRomFolders : []

                                Text {
                                    visible: wiiuSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "Cemu is not set up yet. Scan the folder it is in, or add Cemu.exe."
                                    color: Theme.textSecondary; font.pixelSize: 16
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: wiiuSection.emulators
                                    delegate: ListRow {
                                        id: wiiuRow
                                        required property var modelData
                                        width: emulatorsColumn.width

                                        Column {
                                            anchors {
                                                left: parent.left
                                                right: wiiuButtons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: wiiuRow.modelData.brand
                                                      + (wiiuRow.modelData.version ? "  " + wiiuRow.modelData.version : "")
                                                color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (wiiuRow.modelData.missing ? "Missing: " : "")
                                                      + wiiuRow.modelData.exe
                                                color: wiiuRow.modelData.missing ? Theme.dangerText : Theme.textSecondary
                                                font.pixelSize: 14
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: wiiuButtons
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            PillButton {
                                                id: wiiuDefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultWiiUEmulator(wiiuRow.modelData.id)
                                                }
                                                readonly property bool isDefault: wiiuRow.modelData.isDefault === true
                                                text: wiiuDefaultPill.isDefault ? "Default" : "Make default"
                                                active: wiiuDefaultPill.isDefault
                                                size: 38
                                                onClicked: wiiuDefaultPill.padActivate()
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            RemoveButton {
                                                id: wiiuRemove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeWiiUEmulator(wiiuRow.modelData.id)
                                                }
                                                label: "Remove from Vortex"
                                                onClicked: padActivate()
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: wiiuSection.folders.length === 0 ? "No Wii U game folders yet." : "Game folders"
                                    topPadding: 24
                                    color: Theme.textPrimary; font.pixelSize: 21; font.weight: Font.Bold; font.letterSpacing: -0.3
                                }
                                Repeater {
                                    model: wiiuSection.folders
                                    delegate: ListRow {
                                        id: wiiuFolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56
                                        folder: true

                                        Text {
                                            anchors {
                                                left: parent.left; leftMargin: 34
                                                right: wiiuFolderRemove.visible ? wiiuFolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: wiiuFolderRow.modelData.path + "   ("
                                                  + (wiiuFolderRow.modelData.own ? "added here" : wiiuFolderRow.modelData.from)
                                                  + (wiiuFolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: wiiuFolderRow.modelData.missing ? Theme.dangerText
                                                 : wiiuFolderRow.modelData.own ? Theme.textPrimary : Theme.textSecondary
                                            font.pixelSize: 16
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        RemoveButton {
                                            id: wiiuFolderRemove
                                            visible: wiiuFolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeWiiURomFolder(wiiuFolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            label: "Stop looking in this folder"
                                            onClicked: padActivate()
                                        }
                                    }
                                }

                                Item { width: 1; height: 14 }

                                PillButton {
                                    readonly property bool padTarget: true
                                    function padActivate() { wiiuFolderDialog.open() }
                                    text: "Add Wii U folder"
                                    size: 40
                                    onClicked: padActivate()
                                }

                                FolderDialog {
                                    id: wiiuFolderDialog
                                    title: "Folder you keep Wii U games in"
                                    onAccepted: {
                                        if (!settingsRoot.api) return
                                        settingsRoot.api.addWiiURomFolder(String(wiiuFolderDialog.selectedFolder))
                                        settingsRoot.switchStatus = "Wii U folder added \u2014 rescanning library\u2026"
                                    }
                                }
                            }

                            // ── Original Xbox: xemu, the one emulator Vortex starts
                            // Xbox games in. The folders are xemu's games folder
                            // (its xemu.toml) plus the ones added here.
                            Column {
                                id: xboxSection
                                visible: settingsRoot.emuPlatform === "xbox"
                                Layout.fillWidth: true
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.xboxEmulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.xboxRomFolders : []

                                Text {
                                    visible: xboxSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "xemu is not set up yet. Scan the folder it is in, or add xemu.exe."
                                    color: Theme.textSecondary; font.pixelSize: 16
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: xboxSection.emulators
                                    delegate: ListRow {
                                        id: xboxRow
                                        required property var modelData
                                        width: emulatorsColumn.width

                                        Column {
                                            anchors {
                                                left: parent.left
                                                right: xboxRemove.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: xboxRow.modelData.brand
                                                      + (xboxRow.modelData.version ? "  " + xboxRow.modelData.version : "")
                                                color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (xboxRow.modelData.missing ? "Missing: " : "") + xboxRow.modelData.exe
                                                color: xboxRow.modelData.missing ? Theme.dangerText : Theme.textSecondary
                                                font.pixelSize: 14
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        // Takes it out of Vortex only; nothing on disk is touched.
                                        RemoveButton {
                                            id: xboxRemove
                                            readonly property bool padTarget: true
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeXboxEmulator()
                                            }
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            label: "Remove from Vortex"
                                            onClicked: padActivate()
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    text: xboxSection.folders.length === 0 ? "No Xbox game folders yet." : "Game folders"
                                    topPadding: 24
                                    color: Theme.textPrimary; font.pixelSize: 21; font.weight: Font.Bold; font.letterSpacing: -0.3
                                    wrapMode: Text.WordWrap
                                }
                                Repeater {
                                    model: xboxSection.folders
                                    delegate: ListRow {
                                        id: xboxFolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56
                                        folder: true

                                        Text {
                                            anchors {
                                                left: parent.left; leftMargin: 34
                                                right: xboxFolderRemove.visible ? xboxFolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: xboxFolderRow.modelData.path + "   ("
                                                  + (xboxFolderRow.modelData.own ? "added here" : xboxFolderRow.modelData.from)
                                                  + (xboxFolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: xboxFolderRow.modelData.missing ? Theme.dangerText
                                                 : xboxFolderRow.modelData.own ? Theme.textPrimary : Theme.textSecondary
                                            font.pixelSize: 16
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; xemu's own games folder follows xemu.
                                        RemoveButton {
                                            id: xboxFolderRemove
                                            visible: xboxFolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeXboxRomFolder(xboxFolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            label: "Stop looking in this folder"
                                            onClicked: padActivate()
                                        }
                                    }
                                }

                                Item { width: 1; height: 14 }

                                PillButton {
                                    readonly property bool padTarget: true
                                    function padActivate() { xboxFolderDialog.open() }
                                    text: "Add Xbox folder"
                                    size: 40
                                    onClicked: padActivate()
                                }

                                FolderDialog {
                                    id: xboxFolderDialog
                                    title: "Folder you keep Xbox disc images (XISO) in"
                                    onAccepted: {
                                        if (!settingsRoot.api) return
                                        settingsRoot.api.addXboxRomFolder(String(xboxFolderDialog.selectedFolder))
                                        settingsRoot.switchStatus = "Xbox folder added \u2014 rescanning library\u2026"
                                    }
                                }
                            }

                            // ── Xbox 360: Xenia, started through the Xenia Manager it
                            // sits in when there is one. The folders are Xenia
                            // Manager's and Xenia's own plus the ones added here.
                            Column {
                                id: x360Section
                                visible: settingsRoot.emuPlatform === "x360"
                                Layout.fillWidth: true
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.xbox360Emulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.xbox360RomFolders : []

                                Text {
                                    visible: x360Section.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "Xenia is not set up yet. Scan the folder Xenia Manager or Xenia is in, or add its exe."
                                    color: Theme.textSecondary; font.pixelSize: 16
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: x360Section.emulators
                                    delegate: ListRow {
                                        id: x360Row
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: x360Row.modelData.manager ? 92 : 68

                                        Column {
                                            anchors {
                                                left: parent.left
                                                right: x360Remove.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: x360Row.modelData.brand
                                                      + (x360Row.modelData.version ? "  " + x360Row.modelData.version : "")
                                                      + (x360Row.modelData.manager ? "  \u2014 via Xenia Manager" : "")
                                                color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (x360Row.modelData.missing ? "Missing: " : "") + x360Row.modelData.exe
                                                color: x360Row.modelData.missing ? Theme.dangerText : Theme.textSecondary
                                                font.pixelSize: 14
                                                elide: Text.ElideMiddle
                                            }
                                            Text {
                                                visible: !!x360Row.modelData.manager
                                                width: parent.width
                                                text: "Starts games through Xenia Manager, adding any it does not list yet."
                                                color: Theme.textSecondary
                                                font.pixelSize: 14
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        // Takes it out of Vortex only; nothing on disk is touched.
                                        RemoveButton {
                                            id: x360Remove
                                            readonly property bool padTarget: true
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeXbox360Emulator()
                                            }
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            label: "Remove from Vortex"
                                            onClicked: padActivate()
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    text: x360Section.folders.length === 0 ? "No Xbox 360 game folders yet." : "Game folders"
                                    topPadding: 24
                                    color: Theme.textPrimary; font.pixelSize: 21; font.weight: Font.Bold; font.letterSpacing: -0.3
                                    wrapMode: Text.WordWrap
                                }
                                Repeater {
                                    model: x360Section.folders
                                    delegate: ListRow {
                                        id: x360FolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56
                                        folder: true

                                        Text {
                                            anchors {
                                                left: parent.left; leftMargin: 34
                                                right: x360FolderRemove.visible ? x360FolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: x360FolderRow.modelData.path + "   ("
                                                  + (x360FolderRow.modelData.own ? "added here" : x360FolderRow.modelData.from)
                                                  + (x360FolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: x360FolderRow.modelData.missing ? Theme.dangerText
                                                 : x360FolderRow.modelData.own ? Theme.textPrimary : Theme.textSecondary
                                            font.pixelSize: 16
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the others follow Xenia Manager and Xenia.
                                        RemoveButton {
                                            id: x360FolderRemove
                                            visible: x360FolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeXbox360RomFolder(x360FolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            label: "Stop looking in this folder"
                                            onClicked: padActivate()
                                        }
                                    }
                                }

                                Item { width: 1; height: 14 }

                                PillButton {
                                    readonly property bool padTarget: true
                                    function padActivate() { x360FolderDialog.open() }
                                    text: "Add Xbox 360 folder"
                                    size: 40
                                    onClicked: padActivate()
                                }

                                FolderDialog {
                                    id: x360FolderDialog
                                    title: "Folder you keep Xbox 360 games in"
                                    onAccepted: {
                                        if (!settingsRoot.api) return
                                        settingsRoot.api.addXbox360RomFolder(String(x360FolderDialog.selectedFolder))
                                        settingsRoot.switchStatus = "Xbox 360 folder added \u2014 rescanning library\u2026"
                                    }
                                }
                            }

                            // ── PS3: RPCS3. Its games are the ones in its own game
                            // list and on its hard drive, plus the disc folders and
                            // images in its games folder and the folders added here.
                            Column {
                                id: ps3Section
                                visible: settingsRoot.emuPlatform === "ps3"
                                Layout.fillWidth: true
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.ps3Emulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.ps3RomFolders : []

                                Text {
                                    visible: ps3Section.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "RPCS3 is not set up yet. Scan the folder it is in, or add rpcs3.exe."
                                    color: Theme.textSecondary; font.pixelSize: 16
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: ps3Section.emulators
                                    delegate: ListRow {
                                        id: ps3Row
                                        required property var modelData
                                        width: emulatorsColumn.width

                                        Column {
                                            anchors {
                                                left: parent.left
                                                right: ps3Remove.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: ps3Row.modelData.brand
                                                      + (ps3Row.modelData.version ? "  " + ps3Row.modelData.version : "")
                                                color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (ps3Row.modelData.missing ? "Missing: " : "") + ps3Row.modelData.exe
                                                color: ps3Row.modelData.missing ? Theme.dangerText : Theme.textSecondary
                                                font.pixelSize: 14
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        // Takes it out of Vortex only; nothing on disk is touched.
                                        RemoveButton {
                                            id: ps3Remove
                                            readonly property bool padTarget: true
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removePs3Emulator()
                                            }
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            label: "Remove from Vortex"
                                            onClicked: padActivate()
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    text: ps3Section.folders.length === 0 ? "No PS3 game folders yet." : "Game folders"
                                    topPadding: 24
                                    color: Theme.textPrimary; font.pixelSize: 21; font.weight: Font.Bold; font.letterSpacing: -0.3
                                    wrapMode: Text.WordWrap
                                }
                                Repeater {
                                    model: ps3Section.folders
                                    delegate: ListRow {
                                        id: ps3FolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56
                                        folder: true

                                        Text {
                                            anchors {
                                                left: parent.left; leftMargin: 34
                                                right: ps3FolderRemove.visible ? ps3FolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: ps3FolderRow.modelData.path + "   ("
                                                  + (ps3FolderRow.modelData.own ? "added here" : ps3FolderRow.modelData.from)
                                                  + (ps3FolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: ps3FolderRow.modelData.missing ? Theme.dangerText
                                                 : ps3FolderRow.modelData.own ? Theme.textPrimary : Theme.textSecondary
                                            font.pixelSize: 16
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the other follows RPCS3.
                                        RemoveButton {
                                            id: ps3FolderRemove
                                            visible: ps3FolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removePs3RomFolder(ps3FolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            label: "Stop looking in this folder"
                                            onClicked: padActivate()
                                        }
                                    }
                                }

                                Item { width: 1; height: 14 }

                                PillButton {
                                    readonly property bool padTarget: true
                                    function padActivate() { ps3FolderDialog.open() }
                                    text: "Add Ps3 folder"
                                    size: 40
                                    onClicked: padActivate()
                                }

                                FolderDialog {
                                    id: ps3FolderDialog
                                    title: "Folder you keep PS3 games in"
                                    onAccepted: {
                                        if (!settingsRoot.api) return
                                        settingsRoot.api.addPs3RomFolder(String(ps3FolderDialog.selectedFolder))
                                        settingsRoot.switchStatus = "PS3 folder added \u2014 rescanning library\u2026"
                                    }
                                }
                            }

                            // ── PS4: shadPS4, or its QtLauncher, whose selected version
                            // plays. Its games are the ones in the game folders shadPS4
                            // itself lists and the folders added here.
                            Column {
                                id: ps4Section
                                visible: settingsRoot.emuPlatform === "ps4"
                                Layout.fillWidth: true
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.ps4Emulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.ps4RomFolders : []

                                Text {
                                    visible: ps4Section.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "shadPS4 is not set up yet. Scan the folder it is in, or add shadPS4QtLauncher.exe or shadPS4.exe."
                                    color: Theme.textSecondary; font.pixelSize: 16
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: ps4Section.emulators
                                    delegate: ListRow {
                                        id: ps4Row
                                        required property var modelData
                                        width: emulatorsColumn.width

                                        Column {
                                            anchors {
                                                left: parent.left
                                                right: ps4Remove.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: ps4Row.modelData.brand
                                                      + (ps4Row.modelData.version ? "  " + ps4Row.modelData.version : "")
                                                color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: ps4Row.modelData.missing ? "Missing: " + ps4Row.modelData.exe
                                                      : !ps4Row.modelData.ready ? "No shadPS4 version downloaded in " + ps4Row.modelData.exe
                                                      : (ps4Row.modelData.viaLauncher ? "The version selected in " : "") + ps4Row.modelData.exe
                                                color: ps4Row.modelData.missing || !ps4Row.modelData.ready ? Theme.dangerText : Theme.textSecondary
                                                font.pixelSize: 14
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        // Takes it out of Vortex only; nothing on disk is touched.
                                        RemoveButton {
                                            id: ps4Remove
                                            readonly property bool padTarget: true
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removePs4Emulator()
                                            }
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            label: "Remove from Vortex"
                                            onClicked: padActivate()
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    text: ps4Section.folders.length === 0 ? "No PS4 game folders yet." : "Game folders"
                                    topPadding: 24
                                    color: Theme.textPrimary; font.pixelSize: 21; font.weight: Font.Bold; font.letterSpacing: -0.3
                                    wrapMode: Text.WordWrap
                                }
                                Repeater {
                                    model: ps4Section.folders
                                    delegate: ListRow {
                                        id: ps4FolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56
                                        folder: true

                                        Text {
                                            anchors {
                                                left: parent.left; leftMargin: 34
                                                right: ps4FolderRemove.visible ? ps4FolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: ps4FolderRow.modelData.path + "   ("
                                                  + (ps4FolderRow.modelData.own ? "added here" : ps4FolderRow.modelData.from)
                                                  + (ps4FolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: ps4FolderRow.modelData.missing ? Theme.dangerText
                                                 : ps4FolderRow.modelData.own ? Theme.textPrimary : Theme.textSecondary
                                            font.pixelSize: 16
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the others follow shadPS4.
                                        RemoveButton {
                                            id: ps4FolderRemove
                                            visible: ps4FolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removePs4RomFolder(ps4FolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            label: "Stop looking in this folder"
                                            onClicked: padActivate()
                                        }
                                    }
                                }

                                Item { width: 1; height: 14 }

                                PillButton {
                                    readonly property bool padTarget: true
                                    function padActivate() { ps4FolderDialog.open() }
                                    text: "Add PS4 folder"
                                    size: 40
                                    onClicked: padActivate()
                                }

                                FolderDialog {
                                    id: ps4FolderDialog
                                    title: "Folder you keep PS4 games in"
                                    onAccepted: {
                                        if (!settingsRoot.api) return
                                        settingsRoot.api.addPs4RomFolder(String(ps4FolderDialog.selectedFolder))
                                        settingsRoot.switchStatus = "PS4 folder added \u2014 rescanning library\u2026"
                                    }
                                }
                            }

                            // ── PS Vita: Vita3K. Its games are the ones installed in it:
                            // Vita3K plays nothing else, so there are no folders to add.
                            Column {
                                id: vitaSection
                                visible: settingsRoot.emuPlatform === "vita"
                                Layout.fillWidth: true
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.vitaEmulators : []

                                Text {
                                    visible: vitaSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "Vita3K is not set up yet. Scan the folder it is in, or add Vita3K.exe."
                                    color: Theme.textSecondary; font.pixelSize: 16
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: vitaSection.emulators
                                    delegate: ListRow {
                                        id: vitaRow
                                        required property var modelData
                                        width: emulatorsColumn.width

                                        Column {
                                            anchors {
                                                left: parent.left
                                                right: vitaRemove.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: vitaRow.modelData.brand
                                                      + (vitaRow.modelData.version ? "  " + vitaRow.modelData.version : "")
                                                color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (vitaRow.modelData.missing ? "Missing: " : "") + vitaRow.modelData.exe
                                                color: vitaRow.modelData.missing ? Theme.dangerText : Theme.textSecondary
                                                font.pixelSize: 14
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        // Takes it out of Vortex only; nothing on disk is touched.
                                        RemoveButton {
                                            id: vitaRemove
                                            readonly property bool padTarget: true
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeVitaEmulator()
                                            }
                                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                            label: "Remove from Vortex"
                                            onClicked: padActivate()
                                        }
                                    }
                                }

                                Text {
                                    visible: vitaSection.emulators.length > 0
                                    width: emulatorsColumn.width
                                    text: "Games installed in Vita3K: "
                                          + (vitaSection.emulators.length > 0 ? vitaSection.emulators[0].storage : "")
                                    topPadding: 12
                                    color: Theme.textSecondary; font.pixelSize: 16
                                    wrapMode: Text.Wrap
                                }
                            }

                            // On its own line: why a game could not start may name a
                            // file and the folder it belongs in.
                            Text {
                                Layout.fillWidth: true
                                visible: settingsRoot.switchStatus !== ""
                                text: settingsRoot.switchStatus
                                color: Theme.textPrimary; font.pixelSize: 16
                                wrapMode: Text.Wrap
                            }

                            FolderDialog {
                                id: emuFolderDialog
                                title: "Folder your emulators are in"
                                onAccepted: {
                                    if (!settingsRoot.api) return
                                    settingsRoot.switchStatus = "Looking for emulators…"
                                    settingsRoot.api.scanSwitchEmulators(String(emuFolderDialog.selectedFolder))
                                }
                            }

                            FileDialog {
                                id: emuFileDialog
                                title: "Choose an emulator's .exe"
                                nameFilters: ["Emulators (*.exe)"]
                                onAccepted: {
                                    if (!settingsRoot.api) return
                                    const why = settingsRoot.api.addSwitchEmulator(String(emuFileDialog.selectedFile))
                                    settingsRoot.switchStatus = why !== "" ? why : "Added — rescanning library…"
                                }
                            }
                        }
                    }

                    }

                    // ── PAGE: Removed games ──────────────────────────────────
                    //
                    // Games taken out of the library from a card's ⋮ menu. The
                    // scan honours that list, so this page is the only way
                    // back — which is the reason it exists at all.
                    Item {
                    ColumnLayout {
                        anchors { top: parent.top; topMargin: 28; bottom: parent.bottom; bottomMargin: 28 }
                        width: settingsRoot.pageWidth
                        spacing: 14

                        Heading {
                            Layout.topMargin: 0
                            text: "Removed games"
                            note: "Games hidden from the library. Their files were never touched: "
                                  + "restoring one puts it back where it was."
                        }

                        Text {
                            Layout.fillWidth: true
                            Layout.maximumWidth: 620
                            Layout.topMargin: 10
                            visible: removedList.count === 0
                            text: "Nothing removed. Use the three-dot button on a game card to take one out of the library."
                            color: Theme.textSecondary; font.pixelSize: 16
                            wrapMode: Text.WordWrap
                        }

                        ListView {
                            id: removedList
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.maximumHeight: Math.max(1, removedList.contentHeight)
                            visible: removedList.count > 0
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            model: settingsRoot.api ? settingsRoot.api.removedGames : []
                            ScrollBar.vertical: VortexScrollBar { }

                            delegate: ListRow {
                                id: removedRow
                                // An object rather than a path string: the
                                // record carries the identity keys the
                                // bridge matches on as well as the title.
                                required property var modelData
                                required property int index
                                readonly property bool padFocused:
                                    settingsRoot.padShowing && settingsRoot.padLevel === "page"
                                    && settingsRoot.padRow === removedRow.index

                                width: removedList.width - (removedList.contentHeight > removedList.height + 1 ? 14 : 0)
                                height: 60

                                Text {
                                    anchors {
                                        left: parent.left
                                        right: removedSource.left; rightMargin: 16
                                        verticalCenter: parent.verticalCenter
                                    }
                                    text: removedRow.modelData.name
                                    color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                    elide: Text.ElideRight
                                }
                                Text {
                                    id: removedSource
                                    anchors {
                                        right: restoreButton.left; rightMargin: 18
                                        verticalCenter: parent.verticalCenter
                                    }
                                    text: removedRow.modelData.source || ""
                                    color: Theme.textSecondary; font.pixelSize: 14
                                }
                                // No confirm step: putting a game back
                                // cannot lose anything.
                                PillButton {
                                    id: restoreButton
                                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                    text: "Restore"
                                    size: 38
                                    onClicked: settingsRoot.restoreGame(removedRow.modelData)
                                }
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            text: settingsRoot.statusMessage
                            color: Theme.textSecondary; font.pixelSize: 15
                            elide: Text.ElideRight
                        }
                        Item { Layout.fillHeight: true; Layout.preferredHeight: 0 }
                    }
                    }

                    // ── PAGE: AI blocked games ───────────────────────────────
                    Item {
                        AiBlockedPage {
                            id: aiBlockedPage
                            anchors.fill: parent
                            api: settingsRoot.api
                            lineWidth: settingsRoot.pageWidth
                            current: settingsRoot.visible && settingsRoot.activeSection === "AI blocked games"
                            padShowing: settingsRoot.padShowing && settingsRoot.aiListOpen
                        }
                    }

                    // ── PAGE: Recommendations ────────────────────────────────
                    // Taller than most windows, so the page
                    // scrolls rather than squeezing its sections. Same Flickable
                    // + VortexScrollBar pairing as the recommendations tab.
                    Flickable {
                        id: recsPage
                        onContentYChanged: settingsRoot.updateRing()

                        clip: true
                        contentWidth: width
                        contentHeight: recsColumn.height + 68
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: VortexScrollBar { }

                        ColumnLayout {
                            id: recsColumn

                            y: 28
                            width: settingsRoot.pageWidth
                            spacing: 18

                            Heading {
                                Layout.topMargin: 0
                                text: "Mood"
                                note: "How Vortex ranks the picks on the Recommendations tab."
                                ruled: false
                            }

                            // The same four moods as the startup picker, reachable
                            // again without restarting. Picking one re-ranks only —
                            // it does not rescan the disk, so it is cheap enough to
                            // change on a whim.
                            SegmentedPicker {
                                id: moodPicker

                                // Left and right walk the moods, A picks one.
                                readonly property bool padTarget: true
                                property int padIndex: settingsRoot.moodIndex(moodPicker.value)
                                function padStep(direction) {
                                    const next = moodPicker.padIndex + (direction === "right" ? 1 : -1)
                                    if (next < 0)
                                        return false
                                    moodPicker.padIndex = Math.min(settingsRoot.moods.length - 1, next)
                                    return true
                                }
                                function padActivate() { moodPicker.picked(settingsRoot.moods[moodPicker.padIndex].value) }

                                options: settingsRoot.moods
                                value: settingsRoot.api ? settingsRoot.api.currentMood : 3
                                focusedIndex: settingsRoot.padShowing && settingsRoot.padItem === moodPicker
                                              && settingsRoot.padLevel === "page" ? moodPicker.padIndex : -1
                                onPicked: (mood) => { if (settingsRoot.api) settingsRoot.api.setMood(mood) }
                            }

                            Heading {
                                text: "Quality filter"
                            }

                            // Restricts the Discover picks to games that are widely
                            // played, highly rated or newly released. The library
                            // section is deliberately excluded: owned rows carry no
                            // rating counts at all, so "popular" cannot be answered
                            // for them, and the pool is only 18 games for 10 slots.
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 14

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    // Its texts are held to a width that reads well; it is not.
                                    Layout.maximumWidth: Number.POSITIVE_INFINITY
                                    spacing: 3

                                    Text {
                                        text: "Only well-known games"
                                        color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        Layout.maximumWidth: 620
                                        text: "Limits discovery picks to games that are widely played, "
                                              + "highly rated, or newly released. Your own library is unaffected."
                                        color: Theme.textSecondary; font.pixelSize: 14
                                        wrapMode: Text.WordWrap
                                    }
                                }

                                Switch {
                                    id: curatedSwitch
                                    // A pad stop; the ring goes round the whole row.
                                    readonly property bool padTarget: true
                                    readonly property Item padFrame: parent
                                    function padActivate() { settingsRoot.flipSwitch(curatedSwitch) }

                                    HoverHandler { cursorShape: Qt.PointingHandCursor }

                                    Layout.alignment: Qt.AlignVCenter
                                    Layout.rightMargin: 8
                                    padding: 0
                                    implicitWidth: 46
                                    implicitHeight: 26

                                    // api.curatedOnly is the source of truth, but flicking the
                                    // switch makes Switch write `checked` itself, which would
                                    // clobber a plain binding -- the same reason the mood
                                    // ComboBox above uses a Binding element for currentIndex.
                                    Binding {
                                        target: curatedSwitch
                                        property: "checked"
                                        value: settingsRoot.api ? settingsRoot.api.curatedOnly : false
                                    }

                                    onToggled: {
                                        if (settingsRoot.api)
                                            settingsRoot.api.setCuratedOnly(curatedSwitch.checked);
                                    }

                                    indicator: SwitchTrack { on: curatedSwitch.checked }

                                    // The label lives in the RowLayout above, so the
                                    // control itself contributes no extra text.
                                    contentItem: Item {}
                                }
                            }

                            RowRule { }

                            // The AI slop filter (analytics/ai_disclosure.py): Steam's AI
                            // disclosures, IGDB's ai-generated keywords and the user's own
                            // marks. Unlike the curated filter it covers every section and
                            // Browse too. On by default.
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 14

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    // Its texts are held to a width that reads well; it is not.
                                    Layout.maximumWidth: Number.POSITIVE_INFINITY
                                    spacing: 3

                                    Text {
                                        text: "Hide AI slop"
                                        color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        Layout.maximumWidth: 620
                                        text: "Hides games whose art, voices or writing were AI-generated, "
                                              + "going by Steam's AI disclosure and IGDB. AI used only for code, "
                                              + "translation or the store page is fine. Applies to "
                                              + "Recommendations and Browse."
                                        color: Theme.textSecondary; font.pixelSize: 14
                                        wrapMode: Text.WordWrap
                                    }
                                }

                                Switch {
                                    id: aiSlopSwitch
                                    readonly property bool padTarget: true
                                    readonly property Item padFrame: parent
                                    function padActivate() { settingsRoot.flipSwitch(aiSlopSwitch) }

                                    HoverHandler { cursorShape: Qt.PointingHandCursor }

                                    Layout.alignment: Qt.AlignVCenter
                                    Layout.rightMargin: 8
                                    padding: 0
                                    implicitWidth: 46
                                    implicitHeight: 26

                                    // A Binding, not a plain one, for curatedSwitch's reason.
                                    Binding {
                                        target: aiSlopSwitch
                                        property: "checked"
                                        value: settingsRoot.api ? settingsRoot.api.aiSlopFilter : true
                                    }

                                    onToggled: {
                                        if (settingsRoot.api)
                                            settingsRoot.api.setAiSlopFilter(aiSlopSwitch.checked);
                                    }

                                    indicator: SwitchTrack { on: aiSlopSwitch.checked }

                                    contentItem: Item {}
                                }
                            }

                            RowRule { }

                            // On to the filter's list, a section of its own.
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 14

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    // Its texts are held to a width that reads well; it is not.
                                    Layout.maximumWidth: Number.POSITIVE_INFINITY
                                    spacing: 3

                                    Text {
                                        text: "AI blocked games"
                                        color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        Layout.maximumWidth: 620
                                        text: "See every game the filter is hiding, and unblock any of them."
                                        color: Theme.textSecondary; font.pixelSize: 14
                                        wrapMode: Text.WordWrap
                                    }
                                }

                                PillButton {
                                    id: aiSlopListButton
                                    readonly property bool padTarget: true
                                    function padActivate() { settingsRoot.showSection("AI blocked games") }
                                    Layout.alignment: Qt.AlignVCenter
                                    text: "View list"
                                    onClicked: padActivate()
                                }
                            }

                            Heading {
                                text: "Platforms"
                            }

                            // The platform picker. Nothing ticked (the default) is PC
                            // only, exactly as recommendations always were. Ticked
                            // platforms get their own "ON YOUR PLATFORMS" row and,
                            // optionally, reserved Discover slots; the first tick
                            // downloads them in the background. One checkbox per
                            // console is a long list, so it folds away behind this
                            // header, the way the mood picker folds into its button.
                            RowLayout {
                                id: platformHeader

                                property bool expanded: false
                                readonly property var enabled_: settingsRoot.api
                                                                ? settingsRoot.api.enabledPlatforms : []

                                // A unfolds the checkboxes; B from inside them
                                // folds them back (padBack).
                                readonly property bool padTarget: true
                                function padActivate() { platformHeader.expanded = !platformHeader.expanded }

                                Layout.fillWidth: true
                                spacing: 14

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    // Its texts are held to a width that reads well; it is not.
                                    Layout.maximumWidth: Number.POSITIVE_INFINITY
                                    spacing: 3

                                    Text {
                                        text: "Platforms you play on"
                                        color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        readonly property int n: platformHeader.enabled_.length
                                        text: n === 0
                                              ? "PC only. Tick consoles to get picks for them too."
                                              : "PC + " + n + (n === 1 ? " platform" : " platforms")
                                                + (settingsRoot.api && settingsRoot.api.catalogRefreshing
                                                   ? ", downloading their games…" : "")
                                        color: Theme.textSecondary
                                        font.pixelSize: 14
                                        elide: Text.ElideRight
                                    }
                                }

                                PillButton {
                                    Layout.alignment: Qt.AlignVCenter
                                    text: platformHeader.expanded ? "Done" : "Choose"
                                    onClicked: platformHeader.expanded = !platformHeader.expanded
                                }
                            }

                            // The checkboxes, grouped as platforms.json groups them.
                            Rectangle {
                                id: platformBox

                                visible: platformHeader.expanded
                                Layout.fillWidth: true
                                implicitHeight: platformColumn.implicitHeight + 40
                                radius: 12
                                color: Theme.bgPanel

                                Column {
                                    id: platformColumn

                                    anchors { left: parent.left; right: parent.right; top: parent.top; margins: 20 }
                                    spacing: 20

                                    Row {
                                        spacing: 16

                                        Repeater {
                                            model: [
                                                { label: "Select all", all: true },
                                                { label: "Clear", all: false }
                                            ]
                                            delegate: Text {
                                                id: bulkLink
                                                required property var modelData
                                                readonly property bool padTarget: true
                                                function padActivate() { settingsRoot.bulkPlatforms(bulkLink.modelData.all) }
                                                text: bulkLink.modelData.label
                                                color: bulkHover.hovered ? Theme.linkHover : Theme.link
                                                font.pixelSize: 15; font.weight: Font.Bold
                                                HoverHandler { id: bulkHover; cursorShape: Qt.PointingHandCursor }
                                                TapHandler {
                                                    onTapped: settingsRoot.bulkPlatforms(bulkLink.modelData.all)
                                                }
                                            }
                                        }
                                    }

                                    Repeater {
                                        model: settingsRoot.api ? settingsRoot.api.platformGroups : []

                                        delegate: Column {
                                            id: platformGroup
                                            required property var modelData
                                            width: platformColumn.width
                                            spacing: 6

                                            Text {
                                                text: platformGroup.modelData.title
                                                color: Theme.textPrimary
                                                font.pixelSize: 15; font.weight: Font.Bold
                                            }

                                            Flow {
                                                id: platformFlow
                                                width: platformGroup.width
                                                spacing: 4

                                                // Three to a row on the usual width, two
                                                // when narrow, so the labels line up.
                                                readonly property int columns: width >= 480 ? 3 : 2
                                                readonly property real cell:
                                                    (width - spacing * (columns - 1)) / columns

                                                Repeater {
                                                    model: platformGroup.modelData.entries

                                                    delegate: Rectangle {
                                                        id: platformCheck
                                                        required property var modelData

                                                        // A ticks or unticks it.
                                                        readonly property bool padTarget: true
                                                        function padActivate() {
                                                            if (settingsRoot.api)
                                                                settingsRoot.api.setPlatformEnabled(platformCheck.modelData.id,
                                                                                                    !platformCheck.checked)
                                                        }

                                                        readonly property bool checked:
                                                            platformHeader.enabled_.indexOf(platformCheck.modelData.id) >= 0
                                                        readonly property var count:
                                                            settingsRoot.api ? settingsRoot.api.platformCounts[platformCheck.modelData.id]
                                                                             : undefined

                                                        width: platformFlow.cell
                                                        height: 36
                                                        radius: 6
                                                        color: checkHover.hovered ? Theme.bgRaised : "transparent"

                                                        HoverHandler { id: checkHover; cursorShape: Qt.PointingHandCursor }
                                                        TapHandler {
                                                            onTapped: if (settingsRoot.api)
                                                                settingsRoot.api.setPlatformEnabled(platformCheck.modelData.id,
                                                                                                    !platformCheck.checked)
                                                        }

                                                        Rectangle {
                                                            id: checkBox
                                                            anchors { left: parent.left; leftMargin: 6; verticalCenter: parent.verticalCenter }
                                                            width: 20; height: 20; radius: 5
                                                            color: platformCheck.checked ? Theme.blue : Theme.bgInput
                                                            border.width: 1
                                                            border.color: platformCheck.checked ? Theme.blue : Theme.inputBorder
                                                            Behavior on color { ColorAnimation { duration: 120 } }

                                                            LineIcon {
                                                                anchors.centerIn: parent
                                                                visible: platformCheck.checked
                                                                name: "check"; size: 14; weight: 3.4
                                                                color: Theme.inkOnBlue
                                                            }
                                                        }

                                                        Text {
                                                            anchors {
                                                                left: checkBox.right; leftMargin: 8
                                                                right: parent.right; rightMargin: 6
                                                                verticalCenter: parent.verticalCenter
                                                            }
                                                            // The count appears once the catalog has
                                                            // been fetched with every platform.
                                                            text: platformCheck.modelData.label
                                                                  + (platformCheck.count !== undefined
                                                                     ? "  <font color=\"" + Theme.textFaint + "\">"
                                                                       + platformCheck.count + "</font>" : "")
                                                            textFormat: Text.StyledText
                                                            color: platformCheck.checked ? Theme.textPrimary : Theme.textBody
                                                            font.pixelSize: 15
                                                            elide: Text.ElideRight
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            RowRule { }

                            // Reserved Discover slots. The platforms' own row shows
                            // them either way; this decides whether they also get a
                            // few of Discover's twelve places. Inert until a
                            // platform is ticked -- there is nothing to reserve for.
                            RowLayout {
                                id: reserveRow

                                readonly property bool active: platformHeader.enabled_.length > 0

                                Layout.fillWidth: true
                                Layout.topMargin: 4
                                spacing: 14
                                enabled: reserveRow.active
                                opacity: reserveRow.active ? 1.0 : 0.45

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    // Its texts are held to a width that reads well; it is not.
                                    Layout.maximumWidth: Number.POSITIVE_INFINITY
                                    spacing: 3

                                    Text {
                                        text: "Reserve Discover slots for your platforms"
                                        color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        Layout.maximumWidth: 620
                                        text: reserveRow.active
                                              ? "Hold some of Discover's 12 places for games on the platforms you ticked. "
                                                + "Off, they only appear in their own row."
                                              : "Tick a platform above to use this."
                                        color: Theme.textSecondary; font.pixelSize: 14
                                        wrapMode: Text.WordWrap
                                    }

                                    // − n + : how many of the twelve.
                                    Row {
                                        id: stepRow
                                        Layout.topMargin: 6
                                        spacing: 8
                                        visible: reserveSwitch.checked
                                        readonly property int value: settingsRoot.api
                                                                     ? settingsRoot.api.reservedDiscoverSlotCount : 3

                                        Repeater {
                                            model: [-1, 1]
                                            delegate: Rectangle {
                                                id: stepButton
                                                required property int modelData
                                                readonly property int next: stepRow.value + stepButton.modelData
                                                readonly property bool usable: stepButton.next >= 1 && stepButton.next <= 6

                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (stepButton.usable && settingsRoot.api)
                                                        settingsRoot.api.setReservedDiscoverSlotCount(stepButton.next)
                                                }

                                                width: 32; height: 32; radius: Theme.hoverRadius
                                                color: stepHover.hovered && stepButton.usable ? Theme.bgEmphasis : Theme.bgControl
                                                                                                opacity: stepButton.usable ? 1.0 : 0.4

                                                HoverHandler { id: stepHover; cursorShape: Qt.PointingHandCursor }
                                                TapHandler {
                                                    onTapped: if (stepButton.usable && settingsRoot.api)
                                                        settingsRoot.api.setReservedDiscoverSlotCount(stepButton.next)
                                                }

                                                Text {
                                                    anchors.centerIn: parent
                                                    text: stepButton.modelData < 0 ? "−" : "+"
                                                    color: Theme.textBody; font.pixelSize: 15; font.bold: true
                                                }
                                            }
                                        }

                                        Text {
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: stepRow.value + (stepRow.value === 1 ? " slot" : " slots") + " of 12"
                                            color: Theme.textBody; font.pixelSize: 13
                                        }
                                    }
                                }

                                Switch {
                                    id: reserveSwitch
                                    // A pad stop; the ring goes round the whole row.
                                    readonly property bool padTarget: true
                                    readonly property Item padFrame: parent
                                    function padActivate() { settingsRoot.flipSwitch(reserveSwitch) }

                                    HoverHandler { cursorShape: Qt.PointingHandCursor }

                                    Layout.alignment: Qt.AlignVCenter
                                    Layout.rightMargin: 8
                                    padding: 0
                                    implicitWidth: 46
                                    implicitHeight: 26

                                    // Same reason curatedSwitch above uses a Binding
                                    // element: flicking the switch makes it write
                                    // `checked` itself, clobbering a plain binding.
                                    Binding {
                                        target: reserveSwitch
                                        property: "checked"
                                        value: settingsRoot.api ? settingsRoot.api.reserveDiscoverSlots : true
                                    }

                                    onToggled: {
                                        if (settingsRoot.api)
                                            settingsRoot.api.setReserveDiscoverSlots(reserveSwitch.checked);
                                    }

                                    indicator: SwitchTrack { on: reserveSwitch.checked }

                                    // The label lives in the RowLayout above, so the
                                    // control itself contributes no extra text.
                                    contentItem: Item {}
                                }
                            }

                            Heading {
                                text: "Profile"
                            }

                            // Drops the games you have actually played from the
                            // profile the moods rank with, leaving the mood itself
                            // and your hearted games. Neutral is deliberately
                            // exempt -- it has no mood weights to fall back on, so
                            // without a history it would rank on ratings alone.
                            // Played games stay out of the results either way.
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 14

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    // Its texts are held to a width that reads well; it is not.
                                    Layout.maximumWidth: Number.POSITIVE_INFINITY
                                    spacing: 3

                                    Text {
                                        text: "Ignore games you've played"
                                        color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        Layout.maximumWidth: 620
                                        text: "Relaxed, Competitive and Immersive stop using your playtime, "
                                              + "and go on the mood and your favourites instead. Neutral is unaffected."
                                        color: Theme.textSecondary; font.pixelSize: 14
                                        wrapMode: Text.WordWrap
                                    }
                                }

                                Switch {
                                    id: ignorePlayedSwitch
                                    // A pad stop; the ring goes round the whole row.
                                    readonly property bool padTarget: true
                                    readonly property Item padFrame: parent
                                    function padActivate() { settingsRoot.flipSwitch(ignorePlayedSwitch) }

                                    HoverHandler { cursorShape: Qt.PointingHandCursor }

                                    Layout.alignment: Qt.AlignVCenter
                                    Layout.rightMargin: 8
                                    padding: 0
                                    implicitWidth: 46
                                    implicitHeight: 26

                                    // Same reason curatedSwitch above uses a Binding
                                    // element: flicking the switch makes it write
                                    // `checked` itself, clobbering a plain binding.
                                    Binding {
                                        target: ignorePlayedSwitch
                                        property: "checked"
                                        value: settingsRoot.api ? settingsRoot.api.ignorePlayedGames : false
                                    }

                                    onToggled: {
                                        if (settingsRoot.api)
                                            settingsRoot.api.setIgnorePlayedGames(ignorePlayedSwitch.checked);
                                    }

                                    indicator: SwitchTrack { on: ignorePlayedSwitch.checked }

                                    // The label lives in the RowLayout above, so the
                                    // control itself contributes no extra text.
                                    contentItem: Item {}
                                }
                            }

                            RowRule { }

                            // The counterpart. A game that was played AND hearted
                            // counts as played, so it survives this one and only
                            // the pure hearts go -- the same call the cards make
                            // when they say "played" rather than "liked".
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 14

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    // Its texts are held to a width that reads well; it is not.
                                    Layout.maximumWidth: Number.POSITIVE_INFINITY
                                    spacing: 3

                                    Text {
                                        text: "Ignore games you've liked"
                                        color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        Layout.maximumWidth: 620
                                        text: "Drops your favourites from the same three moods. "
                                              + "Turn both of these on and the picks come from the mood alone."
                                        color: Theme.textSecondary; font.pixelSize: 14
                                        wrapMode: Text.WordWrap
                                    }
                                }

                                Switch {
                                    id: ignoreLikedSwitch
                                    // A pad stop; the ring goes round the whole row.
                                    readonly property bool padTarget: true
                                    readonly property Item padFrame: parent
                                    function padActivate() { settingsRoot.flipSwitch(ignoreLikedSwitch) }

                                    HoverHandler { cursorShape: Qt.PointingHandCursor }

                                    Layout.alignment: Qt.AlignVCenter
                                    Layout.rightMargin: 8
                                    padding: 0
                                    implicitWidth: 46
                                    implicitHeight: 26

                                    // Binding element, same reason as the two switches above.
                                    Binding {
                                        target: ignoreLikedSwitch
                                        property: "checked"
                                        value: settingsRoot.api ? settingsRoot.api.ignoreLikedGames : false
                                    }

                                    onToggled: {
                                        if (settingsRoot.api)
                                            settingsRoot.api.setIgnoreLikedGames(ignoreLikedSwitch.checked);
                                    }

                                    indicator: SwitchTrack { on: ignoreLikedSwitch.checked }

                                    // The label lives in the RowLayout above, so the
                                    // control itself contributes no extra text.
                                    contentItem: Item {}
                                }
                            }

                            Heading {
                                text: "Playtime"
                            }

                            // Which figure a Steam game's playtime comes from.
                            //
                            // Off, Vortex uses the total it keeps itself: Steam's
                            // lifetime figure taken once when the game is first
                            // seen, plus every session since, with idle time taken
                            // out. On, Steam games show Steam's own live figure,
                            // untouched -- it counts play started outside the
                            // launcher, but nothing measured how much of it was
                            // spent at a pause menu, so nothing is deducted from it.
                            //
                            // Either way Vortex keeps recording, so this can be
                            // switched back without having lost anything.
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 14

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    // Its texts are held to a width that reads well; it is not.
                                    Layout.maximumWidth: Number.POSITIVE_INFINITY
                                    spacing: 3

                                    Text {
                                        text: "Use Steam's own playtime"
                                        color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        Layout.maximumWidth: 620
                                        text: "Steam games show the total Steam reports, exactly as it reports it. "
                                              + "It counts sessions you started outside Vortex, but none of it can be "
                                              + "broken down into time played and time idle. Leave this off and Vortex "
                                              + "tracks them itself, starting from the hours Steam already had."
                                        color: Theme.textSecondary; font.pixelSize: 14
                                        wrapMode: Text.WordWrap
                                    }
                                }

                                Switch {
                                    id: steamPlaytimeSwitch
                                    // A pad stop; the ring goes round the whole row.
                                    readonly property bool padTarget: true
                                    readonly property Item padFrame: parent
                                    function padActivate() { settingsRoot.flipSwitch(steamPlaytimeSwitch) }

                                    HoverHandler { cursorShape: Qt.PointingHandCursor }

                                    Layout.alignment: Qt.AlignVCenter
                                    Layout.rightMargin: 8
                                    padding: 0
                                    implicitWidth: 46
                                    implicitHeight: 26

                                    // Same reason the switches above use a Binding
                                    // element: flicking the switch writes `checked`
                                    // itself, clobbering a plain binding.
                                    Binding {
                                        target: steamPlaytimeSwitch
                                        property: "checked"
                                        value: settingsRoot.api ? settingsRoot.api.useSteamPlaytime : false
                                    }

                                    onToggled: {
                                        if (settingsRoot.api)
                                            settingsRoot.api.setUseSteamPlaytime(steamPlaytimeSwitch.checked);
                                    }

                                    indicator: SwitchTrack { on: steamPlaytimeSwitch.checked }

                                    // The label lives in the RowLayout above, so the
                                    // control itself contributes no extra text.
                                    contentItem: Item {}
                                }
                            }
                        }
                    }

                    // ── PAGE: Connections ────────────────────────────────────
                    //
                    // Accounts Vortex signs in to on your behalf.
                    Item {
                        id: connectionsPage
                    ColumnLayout {
                        anchors { top: parent.top; topMargin: 28; bottom: parent.bottom }
                        width: settingsRoot.pageWidth
                        spacing: 18

                        Heading {
                            Layout.topMargin: 0
                            text: "Accounts"
                            note: "Accounts Vortex can use to fill in your library."
                        }

                        // The session behind the Library's "Not installed"
                        // switch. Signing in happens on Steam's own page;
                        // Vortex keeps the session, never the password.
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 14

                            readonly property bool signedIn:
                                !!settingsRoot.api && settingsRoot.api.steamSignedIn

                            ColumnLayout {
                                Layout.fillWidth: true
                                // Its texts are held to a width that reads well; it is not.
                                Layout.maximumWidth: Number.POSITIVE_INFINITY
                                spacing: 3

                                Text {
                                    text: "Steam account"
                                    color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                }

                                Text {
                                    Layout.fillWidth: true
                                    Layout.maximumWidth: 620
                                    text: (parent.parent.signedIn
                                           ? "Signed in as the account Steam is using. "
                                           : "Not signed in for the account Steam is using. ")
                                          + "Lets the Library show the Steam games you own but haven't "
                                          + "installed (the Not installed switch). You sign in once per "
                                          + "Steam account, on Steam's own page, and Vortex follows "
                                          + "whichever account Steam is on. Signing out here forgets "
                                          + "only this account's session."
                                    color: Theme.textSecondary; font.pixelSize: 14
                                    wrapMode: Text.WordWrap
                                }
                            }

                            PillButton {
                                id: steamAccountButton
                                readonly property bool signedIn: parent.signedIn
                                readonly property bool padTarget: true
                                function padActivate() {
                                    steamAccountButton.signedIn ? settingsRoot.requestSteamSignOut()
                                                                : settingsRoot.requestSteamSignIn()
                                }
                                Layout.alignment: Qt.AlignVCenter
                                text: steamAccountButton.signedIn ? "Sign out" : "Sign in"
                                onClicked: padActivate()
                            }
                        }

                        RowRule { }

                        // The session Legendary installs, updates and lists
                        // Epic games with. Signing in happens on Epic's own
                        // page; Vortex keeps the session, never the password.
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 14

                            readonly property bool signedIn:
                                !!settingsRoot.api && settingsRoot.api.epicSignedIn
                            readonly property bool available:
                                !!settingsRoot.api && settingsRoot.api.legendaryAvailable

                            ColumnLayout {
                                Layout.fillWidth: true
                                // Its texts are held to a width that reads well; it is not.
                                Layout.maximumWidth: Number.POSITIVE_INFINITY
                                spacing: 3

                                Text {
                                    text: "Epic Games account"
                                    color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
                                }

                                Text {
                                    Layout.fillWidth: true
                                    Layout.maximumWidth: 620
                                    text: parent.parent.available
                                          ? (parent.parent.signedIn
                                             ? "Signed in" + (settingsRoot.api.epicAccount
                                                              ? " as " + settingsRoot.api.epicAccount : "") + ". "
                                             : "Not signed in. ")
                                            + "Shows the Epic games you own (the Not installed switch) and "
                                            + "lets Vortex install, pause, update and uninstall them through "
                                            + "Legendary, an open-source Epic client. You sign in once, on "
                                            + "Epic's own page. Games the Epic Games Launcher installed are "
                                            + "listed and launched either way."
                                          : "Unavailable in this build. Legendary isn't included in this build, so Epic games installed "
                                            + "by the Epic Games Launcher are listed and launched through it, "
                                            + "but sign-in and installs from Vortex are off."
                                    color: Theme.textSecondary; font.pixelSize: 14
                                    wrapMode: Text.WordWrap
                                }
                            }

                            PillButton {
                                id: epicAccountButton
                                readonly property bool signedIn: parent.signedIn
                                readonly property bool padTarget: true
                                function padActivate() {
                                    epicAccountButton.signedIn ? settingsRoot.requestEpicSignOut()
                                                               : settingsRoot.requestEpicSignIn()
                                }
                                visible: parent.available
                                Layout.alignment: Qt.AlignVCenter
                                text: epicAccountButton.signedIn ? "Sign out" : "Sign in"
                                onClicked: padActivate()
                            }
                        }

                        // Holds the rows at the top of the page.
                        Item { Layout.fillHeight: true }
                    }
                    }
                }
            }
        }
    }

    // How wide the pages get, and how far in from the section list.
    readonly property real pageInset: Math.round(Math.max(24, Math.min(56, settingsRoot.width * 0.04)))
    readonly property real pageWidth: Math.max(200, Math.min(860, settingsRoot.width - 230 - 2 * settingsRoot.pageInset))

    // ── Pieces the pages are made of ────────────────────────────────────────
    // A section's title, over the line its first row hangs from.
    component Heading: Column {
        id: heading
        property string text: ""
        property string note: ""
        property bool ruled: true
        Layout.fillWidth: true
        Layout.topMargin: 24
        spacing: 10
        Text {
            text: heading.text
            color: Theme.textPrimary
            font.pixelSize: 21; font.weight: Font.Bold; font.letterSpacing: -0.3
        }
        Text {
            visible: heading.note !== ""
            width: Math.min(620, heading.width)
            text: heading.note
            color: Theme.textSecondary; font.pixelSize: 16
            wrapMode: Text.WordWrap
        }
        Rectangle {
            visible: heading.ruled
            width: heading.width; height: 1
            color: Theme.divider
        }
    }
    // Between two rows of a section.
    component RowRule: Rectangle {
        Layout.fillWidth: true
        implicitHeight: 1
        color: Theme.divider
    }
    // A line or a button in the sketch below.
    component Bit: Rectangle { radius: 2; color: Theme.textFaint }
    // One of the looks a game's page can have: a sketch of it, and its name.
    component PageLook: Rectangle {
        id: look
        property string label
        property string note
        property bool classic: false
        property bool chosen: false
        signal picked()

        // A pad stop; A picks it.
        readonly property bool padTarget: true
        function padActivate() { look.picked() }

        width: 300; height: 252
        radius: 12
        color: lookArea.containsMouse && !settingsRoot.padInControl ? Theme.bgRaised : Theme.bgPanel
        border.width: look.chosen ? 2 : 1
        border.color: look.chosen ? Theme.blue : Theme.borderQuiet
        Behavior on color { ColorAnimation { duration: 120 } }
        Accessible.role: Accessible.RadioButton
        Accessible.name: look.label + " game page"
        Accessible.checked: look.chosen
        Accessible.onPressAction: look.picked()

        // The launcher, and the page on it.
        Rectangle {
            x: 14; y: 14
            width: parent.width - 28; height: 153
            color: Theme.bgWindow
            clip: true

            Rectangle { width: 48; height: parent.height; visible: !look.classic; color: Theme.menuBg }
            Rectangle { x: 48; width: parent.width - 48; height: 16; visible: !look.classic; color: Theme.bgBar }

            Item {
                visible: !look.classic
                x: 48; y: 16; width: parent.width - 48; height: parent.height - 16
                Rectangle { width: parent.width; height: 58; color: Theme.bgEmphasis }
                Rectangle { x: 14; y: 32; width: 38; height: 56; radius: 3; color: Theme.textMuted }
                Bit { x: 62; y: 46; width: 92; height: 9; color: Theme.textPrimary }
                Bit { x: 62; y: 70; width: 40; height: 14; radius: 7; color: Theme.accent }
                Bit { x: 108; y: 70; width: 34; height: 14; radius: 7; color: Theme.bgEmphasis }
                Bit { x: 14; y: 102; width: 120; height: 5 }
                Bit { x: 14; y: 113; width: 104; height: 5 }
                Bit { x: 152; y: 102; width: 58; height: 5 }
                Bit { x: 152; y: 113; width: 44; height: 5 }
            }
            Rectangle {
                visible: look.classic
                anchors.centerIn: parent
                width: parent.width * 0.88; height: parent.height * 0.88
                radius: 7
                color: ClassicTheme.bgPanel
                border.color: ClassicTheme.borderStrong
                Rectangle { x: 1; y: 1; width: parent.width - 2; height: 84; radius: 6; color: Theme.bgEmphasis }
                Bit { x: 14; y: 40; width: 92; height: 9; color: Theme.textPrimary }
                Rectangle { x: 1; y: 58; width: parent.width - 2; height: 27; color: Theme.borderControl }
                Bit { x: 14; y: 64; width: 44; height: 15; radius: 3; color: Theme.accent }
                Bit { x: 64; y: 64; width: 38; height: 15; radius: 3; color: Theme.textGhost }
                Bit { x: 14; y: 97; width: 206; height: 5 }
                Bit { x: 14; y: 108; width: 176; height: 5 }
                Bit { anchors { right: parent.right; top: parent.top; margins: 7 }
                      width: 11; height: 11; radius: 3; color: Theme.textMuted }
            }
        }

        Rectangle {
            x: 16; y: 187
            width: 20; height: 20; radius: 10
            color: "transparent"
            border.width: 2
            border.color: look.chosen ? Theme.blue : Theme.borderStrong
            Rectangle {
                anchors.centerIn: parent
                visible: look.chosen
                width: 10; height: 10; radius: 5
                color: Theme.blue
            }
        }
        Text {
            x: 48; y: 184
            text: look.label
            color: Theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold
        }
        Text {
            x: 48; y: 208
            width: parent.width - 62
            text: look.note
            color: Theme.textSecondary; font.pixelSize: 14
            elide: Text.ElideRight
        }
        MouseArea {
            id: lookArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: look.picked()
        }
    }
    // One line of a list: an emulator, a folder, a removed game.
    component ListRow: Item {
        id: listRow
        property bool folder: false
        height: 68
        LineIcon {
            visible: listRow.folder
            anchors.verticalCenter: parent.verticalCenter
            name: "folder"
        }
        Rectangle {
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: 1
            color: Theme.divider
        }
    }
    // A game folder that is an emulator's own, only listed here.
    component FolderLine: ListRow {
        id: folderLine
        property string path: ""
        property bool missing: false
        folder: true
        height: 56
        Text {
            anchors { left: parent.left; leftMargin: 34; right: parent.right; verticalCenter: parent.verticalCenter }
            text: folderLine.path
            color: folderLine.missing ? Theme.dangerText : Theme.textSecondary
            font.pixelSize: 16
            elide: Text.ElideMiddle
        }
    }
    component RemoveButton: RoundButton {
        icon: "close"
        size: 38
        iconSize: 18
        quiet: true
    }
}
