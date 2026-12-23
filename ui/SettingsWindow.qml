pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Vortex

// Floating settings panel. The left column lists setting sections; the right
// pane shows the active one. New sections go in the `sections` list and get
// their own page, in the same order, in the StackLayout below.
Popup {
    id: settingsRoot

    property var api: vortexApi
    readonly property var sections: ["General", "UI", "Directories", "Emulators", "Removed games", "Recommendations", "Connections"]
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
        if (settingsRoot.visible) {
            settingsRoot.openEmulators();
        } else {
            settingsRoot.activeSection = "Emulators";
            settingsRoot.settleEmulators(true);
            settingsRoot.open();
            settingsRoot.padReset();
        }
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

    // ── Emulators: the two-panel view ───────────────────────────────────────
    // Clicking Emulators slides a list of platforms out from behind the right
    // pane, over the section list; the right pane shows the selected one's
    // settings. Going back slides the list away again and leaves the right
    // pane as it is.
    //
    // emusOpen is where the view is going and emuSlide how far the list is out
    // (0 to 1). moveEmulators() takes the next step from wherever things are,
    // on every change of direction and at the end of every animation, so a
    // click midway turns the slide round on the spot.
    readonly property var emuPlatforms: [
        { id: "switch",    name: "Nintendo Switch" },
        { id: "3ds",       name: "Nintendo 3DS" },
        { id: "ds",        name: "Nintendo DS" },
        { id: "n64",       name: "Nintendo 64" },
        { id: "nes",       name: "NES / Famicom" },
        { id: "snes",      name: "SNES / Super Famicom" },
        { id: "a2600",     name: "Atari 2600" },
        { id: "a5200",     name: "Atari 5200" },
        { id: "a7800",     name: "Atari 7800" },
        { id: "jaguar",    name: "Atari Jaguar" },
        { id: "genesis",   name: "Genesis / 32X / CD" },
        { id: "saturn",    name: "Sega Saturn" },
        { id: "dreamcast", name: "Sega Dreamcast" },
        { id: "cdi",       name: "Philips CD-i" },
        { id: "gb",        name: "Game Boy / Color / Advance" },
        { id: "ps1",       name: "PlayStation" },
        { id: "psp",       name: "PlayStation Portable" },
        { id: "ps2",       name: "PlayStation 2" },
        { id: "gc",        name: "GameCube" },
        { id: "wii",       name: "Wii" },
        { id: "wiiu",      name: "Wii U" },
        { id: "xbox",      name: "Original Xbox" },
        { id: "x360",      name: "Xbox 360" },
        { id: "ps3",       name: "PlayStation 3" },
        { id: "ps4",       name: "PlayStation 4" },
        { id: "vita",      name: "PS Vita" }
    ]
    property string emuPlatform: "switch"
    readonly property int emuPlatformIndex: {
        for (let i = 0; i < settingsRoot.emuPlatforms.length; ++i)
            if (settingsRoot.emuPlatforms[i].id === settingsRoot.emuPlatform) return i
        return 0
    }

    property bool emusOpen: false
    property real emuSlide: 0
    // The platform list's opacity, and the right pane's.
    property real listFade: 0
    property real pageFade: 1
    // The section the right pane shows: activeSection, except while the old
    // one fades out for Emulators.
    property string shownSection: "General"

    NumberAnimation {
        id: slideAnim
        target: settingsRoot; property: "emuSlide"
        duration: 300; easing.type: Easing.OutCubic
        onFinished: settingsRoot.moveEmulators()
    }
    NumberAnimation {
        id: pageAnim
        target: settingsRoot; property: "pageFade"
        duration: 150
        onFinished: settingsRoot.moveEmulators()
    }
    NumberAnimation {
        id: listAnim
        target: settingsRoot; property: "listFade"
        duration: 150
    }
    function animateTo(anim, value) {
        if (anim.running ? anim.to === value : settingsRoot[anim.property] === value)
            return
        anim.to = value
        anim.restart()
    }

    function openEmulators() {
        if (settingsRoot.emusOpen)
            return
        settingsRoot.commitSlide()
        settingsRoot.emusOpen = true
        settingsRoot.activeSection = "Emulators"
        settingsRoot.padLevel = "platforms"
        settingsRoot.padOnBack = false
        platformList.positionViewAtIndex(settingsRoot.emuPlatformIndex, ListView.Contain)
        settingsRoot.moveEmulators()
    }
    function closeEmulators() {
        if (!settingsRoot.emusOpen)
            return
        settingsRoot.emusOpen = false
        settingsRoot.padLevel = "sidebar"
        settingsRoot.moveEmulators()
    }

    function moveEmulators() {
        const swap = settingsRoot.shownSection !== settingsRoot.activeSection
        if (settingsRoot.emusOpen && settingsRoot.emuSlide < 1) {
            // From rest the right pane empties before anything moves. Turned
            // round midway, it only has to when it shows another section.
            if (settingsRoot.emuSlide === 0 || swap) {
                if (settingsRoot.pageFade > 0) {
                    settingsRoot.animateTo(pageAnim, 0)
                    if (settingsRoot.emuSlide === 0)
                        return
                } else {
                    settingsRoot.shownSection = settingsRoot.activeSection
                }
            }
            settingsRoot.animateTo(slideAnim, 1)
            return
        }
        if (!settingsRoot.emusOpen) {
            if (settingsRoot.emuSlide > 0) {
                settingsRoot.animateTo(slideAnim, 0)
            } else {
                slideAnim.stop()
                listAnim.stop()
                settingsRoot.listFade = 0
            }
        }
        if (swap && settingsRoot.pageFade > 0) {
            settingsRoot.animateTo(pageAnim, 0)
            return
        }
        settingsRoot.shownSection = settingsRoot.activeSection
        settingsRoot.animateTo(pageAnim, 1)
        if (settingsRoot.emusOpen)
            settingsRoot.animateTo(listAnim, 1)
    }

    // Straight to either end, with nothing moving: for a panel not on screen.
    function settleEmulators(open) {
        slideAnim.stop()
        pageAnim.stop()
        listAnim.stop()
        settingsRoot.emusOpen = open
        settingsRoot.emuSlide = open ? 1 : 0
        settingsRoot.listFade = open ? 1 : 0
        settingsRoot.pageFade = 1
        settingsRoot.shownSection = settingsRoot.activeSection
        if (open)
            platformList.positionViewAtIndex(settingsRoot.emuPlatformIndex, ListView.Contain)
    }

    // A section picked in the sidebar, shown at once.
    function showSection(name) {
        settingsRoot.armedIndex = -1
        settingsRoot.activeSection = name
        pageAnim.stop()
        settingsRoot.pageFade = 1
        settingsRoot.shownSection = name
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
    // Emulators has a third between them, its platform list ("platforms"),
    // with the back button above the first platform.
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
    // In the platform list: on its back button.
    property bool padOnBack: false
    property Item padItem: null
    property int padRow: 0
    // On an armed directory row: 0 is REMOVE, 1 CANCEL. Starts on CANCEL so
    // a stray press deletes nothing.
    property int padArmedChoice: 1
    // The right stick is moving the card size slider; saved once it rests.
    property bool padSliding: false

    // For main.qml's controller hint bar.
    readonly property bool padMenuOpen: moodPicker.popup.visible
    // The AI slop filter's list window, over this panel; it takes the pad.
    readonly property bool aiListOpen: aiSlopListWindow.visible
    readonly property string aiListSection: aiSlopListWindow.activeSection
    readonly property bool padArmed: settingsRoot.armedIndex >= 0

    readonly property bool padOnList:
        settingsRoot.activeSection === "Directories" || settingsRoot.activeSection === "Removed games"

    function padReset() {
        settingsRoot.padLevel = settingsRoot.emusOpen ? "platforms" : "sidebar"
        settingsRoot.padOnBack = false
        settingsRoot.padItem = null
        settingsRoot.padRow = 0
        settingsRoot.padArmedChoice = 1
        moodPicker.popup.close()
    }

    onActiveSectionChanged: {
        settingsRoot.padItem = null
        settingsRoot.padRow = 0
        moodPicker.popup.close()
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
            page.contentY = Math.max(0, top - 12)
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
        if (settingsRoot.emuSlide < 1)
            return
        if (direction === "right") {
            if (!settingsRoot.padOnBack)
                settingsRoot.padEnterPage()
            return
        }
        if (direction !== "up" && direction !== "down")
            return
        const at = settingsRoot.emuPlatformIndex
        if (settingsRoot.padOnBack) {
            settingsRoot.padOnBack = direction === "up"
        } else if (direction === "up" && at === 0) {
            settingsRoot.padOnBack = true
        } else {
            const next = Math.min(settingsRoot.emuPlatforms.length - 1, at + (direction === "down" ? 1 : -1))
            settingsRoot.selectPlatform(settingsRoot.emuPlatforms[next].id)
        }
    }

    // Where a page goes back to.
    function padLeavePage() {
        settingsRoot.padLevel = settingsRoot.emusOpen ? "platforms" : "sidebar"
        settingsRoot.padOnBack = false
    }

    // ── Entry points from main.qml ──────────────────────────────────────────
    function padEnterPage() {
        if (settingsRoot.activeSection === "Emulators" && !settingsRoot.emusOpen) {
            settingsRoot.openEmulators()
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
        if (aiSlopListWindow.visible) {
            aiSlopListWindow.padNavigate(direction)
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
            // Emulators too only shows its page here; A or right opens it.
            settingsRoot.showSection(settingsRoot.sections[next])
            return
        }
        if (settingsRoot.padLevel === "platforms") {
            settingsRoot.padPlatformMove(direction)
            return
        }

        // The mood dropdown open: up/down walk its list.
        if (moodPicker.popup.visible) {
            if (direction === "down") moodPicker.incrementCurrentIndex()
            else if (direction === "up") moodPicker.decrementCurrentIndex()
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
        if (aiSlopListWindow.visible) {
            aiSlopListWindow.padAccept()
            return
        }
        if (settingsRoot.padLevel === "platforms" && settingsRoot.padOnBack) {
            settingsRoot.closeEmulators()
            return
        }
        if (settingsRoot.padLevel !== "page") {
            settingsRoot.padEnterPage()
            return
        }
        if (moodPicker.popup.visible) {
            const i = moodPicker.highlightedIndex
            if (i >= 0 && settingsRoot.api)
                settingsRoot.api.setMood(settingsRoot.moods[i].id)
            moodPicker.popup.close()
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
        if (aiSlopListWindow.visible)
            return aiSlopListWindow.padBack()
        if (moodPicker.popup.visible) {
            moodPicker.popup.close()
            return true
        }
        if (settingsRoot.padLevel === "platforms") {
            settingsRoot.closeEmulators()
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
        if (aiSlopListWindow.visible) {
            aiSlopListWindow.padFocusSearch()
            return
        }
        if (settingsRoot.activeSection === "Directories")
            settingsRoot.requestAddDirectory()
    }

    // Right stick: left/right move the selected slider (or the page's only
    // one), up/down scroll the page when it is a scrolling one.
    function padAdjust(direction) {
        if (aiSlopListWindow.visible)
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
        aiSlopListWindow.close()
        // It opens again collapsed.
        settingsRoot.statusWanted = false
        settingsRoot.settleEmulators(false)
    }

    AiSlopListWindow { id: aiSlopListWindow }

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
    // and the picker cards in main.qml. The names are user-visible in both
    // places — explain() writes "Fits your <name> mood" onto the cards — so
    // they must not drift apart. The accents no longer can: both this list and
    // main.qml's cards read them from Theme.
    readonly property var moods: [
        { id: 3, name: "Neutral",     icon: "🎯", accent: Theme.moodNeutral },
        { id: 0, name: "Relaxed",     icon: "🌿", accent: Theme.moodRelaxed },
        { id: 1, name: "Competitive", icon: "⚔️", accent: Theme.moodCompetitive },
        { id: 2, name: "Immersive",   icon: "🌌", accent: Theme.moodImmersive }
    ]

    // Position of a mood id in `moods`. Falls back to 0 — Neutral, which is
    // also the bridge's default — rather than -1, so the picker always has
    // something to show.
    function moodIndex(id) {
        for (let i = 0; i < settingsRoot.moods.length; ++i) {
            if (settingsRoot.moods[i].id === id)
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

    width: Math.min(parent.width * 0.62, 940)
    height: Math.min(parent.height * 0.62, 600)
    x: (parent.width - width) / 2
    y: (parent.height - height) / 2
    modal: true; focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    padding: 0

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

    // Basic's own modal dim, made explicit so it can clear while ghosted.
    Overlay.modal: Rectangle {
        color: settingsRoot.ghosted ? "transparent" : Theme.dim
        Behavior on color { ColorAnimation { duration: 150 } }
    }

    background: Rectangle {
        color: settingsRoot.ghosted ? "transparent" : Theme.bgPanel
        radius: 20
        border.color: settingsRoot.ghosted ? Theme.ghostLine : Theme.borderQuiet
        border.width: 1
        Behavior on color { ColorAnimation { duration: 150 } }
        Behavior on border.color { ColorAnimation { duration: 150 } }
    }

    contentItem: RowLayout {
        spacing: 0

        // ── LEFT COLUMN: section list ────────────────────────────────────────
        Rectangle {
            id: sidebar
            Layout.preferredWidth: 230
            Layout.fillHeight: true
            color: settingsRoot.ghosted ? "transparent" : Theme.bgSunken
            radius: 20
            Behavior on color { ColorAnimation { duration: 150 } }

            // Square off the inner edge so only the outer corners stay rounded.
            Rectangle {
                anchors { top: parent.top; bottom: parent.bottom; right: parent.right }
                width: 20
                color: sidebar.color
            }

            Column {
                anchors { top: parent.top; left: parent.left; right: parent.right; margins: 25 }
                spacing: 18
                // Under the platform list, or about to be.
                enabled: !settingsRoot.emusOpen

                Text {
                    text: "SETTINGS"
                    color: Theme.textFaint; font.pixelSize: 12; font.bold: true; font.letterSpacing: 2
                    opacity: settingsRoot.ghosted ? 0 : 1
                    Behavior on opacity { NumberAnimation { duration: 150 } }
                }

                Column {
                    width: parent.width - 25
                    spacing: 6

                    Repeater {
                        model: settingsRoot.sections
                        delegate: Rectangle {
                            id: sectionButton
                            required property string modelData

                            readonly property bool active:
                                settingsRoot.activeSection === sectionButton.modelData
                            readonly property bool padFocused:
                                sectionButton.active && settingsRoot.padShowing
                                && settingsRoot.padLevel === "sidebar"

                            width: parent.width; height: 40; radius: 8
                            color: settingsRoot.ghosted ? "transparent"
                                 : sectionButton.active ? Theme.bgActive
                                 : (sectionArea.containsMouse ? Theme.bgRaised : "transparent")
                            border.width: sectionButton.padFocused ? 2 : (settingsRoot.ghosted ? 1 : 0)
                            border.color: sectionButton.padFocused ? Theme.focusRing
                                        : (sectionButton.active ? Theme.ghostLine : Theme.ghostLineFaint)

                            Rectangle {
                                anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                                width: 3; height: 20; radius: 2
                                color: settingsRoot.ghosted ? Theme.ghostLine : Theme.accent
                                visible: sectionButton.active
                            }

                            Text {
                                anchors { left: parent.left; leftMargin: 18; verticalCenter: parent.verticalCenter }
                                text: sectionButton.modelData
                                font.pixelSize: 14
                                font.bold: sectionButton.active
                                color: sectionButton.active ? Theme.textPrimary : Theme.textMuted
                                opacity: settingsRoot.ghosted ? 0 : 1
                                Behavior on opacity { NumberAnimation { duration: 150 } }
                            }

                            MouseArea {
                                id: sectionArea
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                // Either way a row armed on the Directories page is
                                // not still armed when the user returns to it.
                                onClicked: {
                                    settingsRoot.armedIndex = -1;
                                    if (sectionButton.modelData === "Emulators")
                                        settingsRoot.openEmulators();
                                    else
                                        settingsRoot.showSection(sectionButton.modelData);
                                }
                            }
                        }
                    }
                }
            }

            // Set from project() in CMakeLists.txt via main_ui.cpp.
            Text {
                anchors { left: parent.left; bottom: parent.bottom; margins: 25 }
                text: "VORTEX v" + Qt.application.version
                color: Theme.textFaint; font.pixelSize: 11; font.bold: true; font.letterSpacing: 2
                opacity: settingsRoot.ghosted ? 0 : 1
                Behavior on opacity { NumberAnimation { duration: 150 } }
            }

            // ── Emulators' platform list ─────────────────────────────────────────────
            // Covers the whole column and is cut off at the divider, which it slides
            // out from behind.
            Item {
                id: platformClip
                anchors.fill: parent
                clip: true
                visible: settingsRoot.emuSlide > 0

                // Its outline shows on the left only: the right end is past the cut.
                Rectangle {
                    id: platformPanel
                    x: platformClip.width * (1 - settingsRoot.emuSlide)
                    width: platformClip.width + radius
                    height: parent.height
                    radius: 20
                    color: Theme.bgSunken
                    border.width: 1
                    border.color: Theme.divider

                    // Keeps the mouse off the section list underneath.
                    MouseArea {
                        anchors.fill: parent
                        hoverEnabled: true
                        acceptedButtons: Qt.AllButtons
                        onWheel: (wheel) => { wheel.accepted = true }
                    }

                    Item {
                        width: platformClip.width
                        height: parent.height
                        opacity: settingsRoot.listFade
                        enabled: settingsRoot.emusOpen && settingsRoot.emuSlide === 1

                        // Back to the section list; where SETTINGS is on that one.
                        Rectangle {
                            id: platformBack
                            readonly property bool padFocused: settingsRoot.padShowing && settingsRoot.padOnBack
                                                               && settingsRoot.padLevel === "platforms"
                            x: 17; y: 17
                            width: 32; height: 32; radius: 8
                            color: platformBackArea.containsMouse ? Theme.bgEmphasis : "transparent"
                            border.width: platformBack.padFocused ? 2 : 0
                            border.color: Theme.focusRing
                            Accessible.role: Accessible.Button
                            Accessible.name: "Back to settings"
                            Accessible.onPressAction: settingsRoot.closeEmulators()

                            Text {
                                anchors.centerIn: parent
                                // The glyph sits low in its line.
                                anchors.verticalCenterOffset: -2
                                text: "›"
                                color: platformBackArea.containsMouse || platformBack.padFocused
                                       ? Theme.textPrimary : Theme.textSecondary
                                font.pixelSize: 24; font.bold: true
                            }
                            MouseArea {
                                id: platformBackArea
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: settingsRoot.closeEmulators()
                            }
                        }

                        ListView {
                            id: platformList
                            anchors {
                                fill: parent
                                topMargin: 59; bottomMargin: 20
                                leftMargin: 14; rightMargin: 2
                            }
                            clip: true
                            spacing: 6
                            boundsBehavior: Flickable.StopAtBounds
                            model: settingsRoot.emuPlatforms
                            ScrollBar.vertical: VortexScrollBar { }

                            // A row of the section list, by its look.
                            delegate: Rectangle {
                                id: platformRow
                                required property var modelData
                                readonly property bool active: settingsRoot.emuPlatform === platformRow.modelData.id
                                readonly property bool padFocused: platformRow.active && settingsRoot.padShowing
                                                                   && !settingsRoot.padOnBack
                                                                   && settingsRoot.padLevel === "platforms"

                                width: platformList.width - 14
                                height: 40; radius: 8
                                color: platformRow.active ? Theme.bgActive
                                     : (platformRowArea.containsMouse ? Theme.bgRaised : "transparent")
                                border.width: platformRow.padFocused ? 2 : 0
                                border.color: Theme.focusRing

                                Rectangle {
                                    anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                                    width: 3; height: 20; radius: 2
                                    color: Theme.accent
                                    visible: platformRow.active
                                }

                                Text {
                                    anchors {
                                        left: parent.left; leftMargin: 18
                                        right: parent.right; rightMargin: 6
                                        verticalCenter: parent.verticalCenter
                                    }
                                    text: platformRow.modelData.name
                                    // The one long name shrinks to fit.
                                    fontSizeMode: Text.HorizontalFit; minimumPixelSize: 11
                                    font.pixelSize: 14
                                    font.bold: platformRow.active
                                    color: platformRow.active ? Theme.textPrimary : Theme.textMuted
                                    elide: Text.ElideRight
                                }

                                MouseArea {
                                    id: platformRowArea
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        settingsRoot.padLevel = "platforms"
                                        settingsRoot.padOnBack = false
                                        settingsRoot.selectPlatform(platformRow.modelData.id)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        Rectangle {
            Layout.preferredWidth: 1; Layout.fillHeight: true
            color: settingsRoot.ghosted ? Theme.ghostLineFaint : Theme.divider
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

            // Close button
            Rectangle {
                anchors { top: parent.top; right: parent.right; margins: 20 }
                z: 5
                width: 32; height: 32; radius: 8
                color: closeArea.containsMouse && !settingsRoot.ghosted ? Theme.bgEmphasis : "transparent"
                border.width: settingsRoot.ghosted ? 1 : 0
                border.color: Theme.ghostLineFaint
                Text {
                    anchors.centerIn: parent; text: "✕"; color: Theme.textMuted; font.pixelSize: 14
                    opacity: settingsRoot.ghosted ? 0 : 1
                    Behavior on opacity { NumberAnimation { duration: 150 } }
                }
                MouseArea {
                    id: closeArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: settingsRoot.close()
                }
            }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 35
                spacing: 18
                opacity: settingsRoot.pageFade
                // Faded out is not gone: nothing here takes a click unseen.
                enabled: !settingsRoot.emusOpen || settingsRoot.emuSlide === 1

                Text {
                    Layout.fillWidth: true
                    Layout.rightMargin: 40
                    text: settingsRoot.shownSection === "Emulators"
                          ? settingsRoot.emuPlatforms[settingsRoot.emuPlatformIndex].name
                          : settingsRoot.shownSection
                    color: Theme.textPrimary; font.pixelSize: 24; font.bold: true
                    opacity: settingsRoot.ghosted ? 0 : 1
                    Behavior on opacity { NumberAnimation { duration: 150 } }
                }

                // One page per entry in `sections`, in the same order.
                StackLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    // Its own minimum is the tallest page's, which on a short
                    // window is more than the popup has: that pushed the
                    // scrolling pages past the popup's bottom edge.
                    Layout.minimumHeight: 0
                    currentIndex: settingsRoot.sections.indexOf(settingsRoot.shownSection)

                    // ── PAGE: General ────────────────────────────────────────
                    // Scrolls like Emulators: taller than the popup on a small window.
                    Flickable {
                        id: generalPage
                        onContentYChanged: settingsRoot.updateRing()

                        clip: true
                        contentWidth: width
                        contentHeight: generalColumn.height
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: VortexScrollBar { }

                        ColumnLayout {
                            id: generalColumn
                            width: generalPage.width - 14
                            spacing: 18

                            Text {
                                text: "TRAILERS"
                                color: Theme.textFaint; font.pixelSize: 11; font.bold: true; font.letterSpacing: 2
                            }

                            // Where a trailer's sound starts on the details page.
                            // The player's own mute button works either way.
                            RowLayout {
                                Layout.fillWidth: true
                                Layout.maximumWidth: 420
                                spacing: 14

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 3

                                    Text {
                                        text: "Start trailers muted"
                                        color: Theme.textBody; font.pixelSize: 14
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: "Trailers on a game's page play with the sound off until you unmute them."
                                        color: Theme.textMuted; font.pixelSize: 12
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

                                    Layout.alignment: Qt.AlignTop
                                    padding: 0
                                    implicitWidth: 52
                                    implicitHeight: 30

                                    Binding {
                                        target: trailersMutedSwitch
                                        property: "checked"
                                        value: settingsRoot.api ? settingsRoot.api.trailersStartMuted : false
                                    }

                                    onToggled: {
                                        if (settingsRoot.api)
                                            settingsRoot.api.setTrailersStartMuted(trailersMutedSwitch.checked);
                                    }

                                    indicator: Rectangle {
                                        implicitWidth: 52
                                        implicitHeight: 30
                                        radius: height / 2
                                        color: trailersMutedSwitch.checked ? Theme.switchOnBg : Theme.bgSurface
                                        border.width: 1
                                        border.color: trailersMutedSwitch.checked
                                                      ? Theme.switchOn
                                                      : (trailersMutedSwitch.hovered ? Theme.borderControl : Theme.borderMuted)

                                        Behavior on color { ColorAnimation { duration: 150 } }
                                        Behavior on border.color { ColorAnimation { duration: 150 } }

                                        Rectangle {
                                            width: 22; height: 22
                                            radius: height / 2
                                            anchors.verticalCenter: parent.verticalCenter
                                            x: trailersMutedSwitch.checked ? parent.width - width - 4 : 4
                                            color: trailersMutedSwitch.checked ? Theme.switchOn : Theme.bgSwitchHandle

                                            Behavior on x { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                                            Behavior on color { ColorAnimation { duration: 150 } }
                                        }
                                    }

                                    contentItem: Item {}
                                }
                            }

                            Text {
                                Layout.topMargin: 10
                                text: "BACKGROUND"
                                color: Theme.textFaint; font.pixelSize: 11; font.bold: true; font.letterSpacing: 2
                            }

                            // Closing the launcher hands over to VortexTray.exe, a
                            // few-MB process that watches the library and records
                            // sessions exactly as the launcher does.
                            RowLayout {
                                Layout.fillWidth: true
                                Layout.maximumWidth: 420
                                spacing: 14

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 3

                                    Text {
                                        text: "Keep tracking in the system tray"
                                        color: Theme.textBody; font.pixelSize: 14
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: "When you close Vortex, a small tray app keeps recording playtime for "
                                              + "games you start from Steam, shortcuts or other launchers. "
                                              + "Click its icon to open Vortex again."
                                        color: Theme.textMuted; font.pixelSize: 12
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

                                    Layout.alignment: Qt.AlignTop
                                    padding: 0
                                    implicitWidth: 52
                                    implicitHeight: 30

                                    Binding {
                                        target: runInTraySwitch
                                        property: "checked"
                                        value: settingsRoot.api ? settingsRoot.api.runInTray : false
                                    }

                                    onToggled: {
                                        if (settingsRoot.api)
                                            settingsRoot.api.setRunInTray(runInTraySwitch.checked);
                                    }

                                    indicator: Rectangle {
                                        implicitWidth: 52
                                        implicitHeight: 30
                                        radius: height / 2
                                        color: runInTraySwitch.checked ? Theme.switchOnBg : Theme.bgSurface
                                        border.width: 1
                                        border.color: runInTraySwitch.checked
                                                      ? Theme.switchOn
                                                      : (runInTraySwitch.hovered ? Theme.borderControl : Theme.borderMuted)

                                        Behavior on color { ColorAnimation { duration: 150 } }
                                        Behavior on border.color { ColorAnimation { duration: 150 } }

                                        Rectangle {
                                            width: 22; height: 22
                                            radius: height / 2
                                            anchors.verticalCenter: parent.verticalCenter
                                            x: runInTraySwitch.checked ? parent.width - width - 4 : 4
                                            color: runInTraySwitch.checked ? Theme.switchOn : Theme.bgSwitchHandle

                                            Behavior on x { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                                            Behavior on color { ColorAnimation { duration: 150 } }
                                        }
                                    }

                                    contentItem: Item {}
                                }
                            }

                            // Only does anything while the tray is on: it starts the
                            // tray at sign-in, so a reboot does not leave games
                            // untracked until Vortex has been opened once.
                            RowLayout {
                                id: startWithWindowsRow
                                readonly property bool available: settingsRoot.api ? settingsRoot.api.runInTray : false

                                Layout.fillWidth: true
                                Layout.maximumWidth: 420
                                spacing: 14
                                enabled: available
                                opacity: available ? 1 : 0.4
                                Behavior on opacity { NumberAnimation { duration: 150 } }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 3

                                    Text {
                                        text: "Start with Windows"
                                        color: Theme.textBody; font.pixelSize: 14
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: startWithWindowsRow.available
                                              ? "Starts the tray app when you sign in, so games are tracked after a restart "
                                                + "without opening Vortex first."
                                              : "Turn on tray tracking first."
                                        color: Theme.textMuted; font.pixelSize: 12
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

                                    Layout.alignment: Qt.AlignTop
                                    padding: 0
                                    implicitWidth: 52
                                    implicitHeight: 30

                                    Binding {
                                        target: startWithWindowsSwitch
                                        property: "checked"
                                        value: settingsRoot.api ? settingsRoot.api.startWithWindows : false
                                    }

                                    onToggled: {
                                        if (settingsRoot.api)
                                            settingsRoot.api.setStartWithWindows(startWithWindowsSwitch.checked);
                                    }

                                    indicator: Rectangle {
                                        implicitWidth: 52
                                        implicitHeight: 30
                                        radius: height / 2
                                        color: startWithWindowsSwitch.checked ? Theme.switchOnBg : Theme.bgSurface
                                        border.width: 1
                                        border.color: startWithWindowsSwitch.checked
                                                      ? Theme.switchOn
                                                      : (startWithWindowsSwitch.hovered ? Theme.borderControl : Theme.borderMuted)

                                        Behavior on color { ColorAnimation { duration: 150 } }
                                        Behavior on border.color { ColorAnimation { duration: 150 } }

                                        Rectangle {
                                            width: 22; height: 22
                                            radius: height / 2
                                            anchors.verticalCenter: parent.verticalCenter
                                            x: startWithWindowsSwitch.checked ? parent.width - width - 4 : 4
                                            color: startWithWindowsSwitch.checked ? Theme.switchOn : Theme.bgSwitchHandle

                                            Behavior on x { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                                            Behavior on color { ColorAnimation { duration: 150 } }
                                        }
                                    }

                                    contentItem: Item {}
                                }
                            }

                            Text {
                                Layout.topMargin: 8
                                text: "DATA"
                                color: Theme.textFaint; font.pixelSize: 11; font.bold: true; font.letterSpacing: 2
                            }

                            // The IGDB catalog Discover picks from: every platform, plus
                            // the Steam-popular PC games IGDB has too few ratings
                            // for. It refreshes itself every five days; this
                            // starts one now. The current picks stay until the new
                            // catalog is stored.
                            RowLayout {
                                id: catalogRow
                                Layout.fillWidth: true
                                Layout.maximumWidth: 420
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
                                    spacing: 3

                                    Text {
                                        text: "IGDB game catalog"
                                        color: Theme.textBody; font.pixelSize: 14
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
                                               ? Theme.caution : Theme.textMuted
                                        font.pixelSize: 12
                                        wrapMode: Text.WordWrap
                                    }
                                }

                                Rectangle {
                                    id: catalogButton
                                    readonly property bool padTarget: true
                                    function padActivate() {
                                        if (catalogRow.busy) return
                                        catalogRow.failure = ""
                                        if (settingsRoot.api)
                                            settingsRoot.api.refreshCatalog()
                                    }
                                    Layout.alignment: Qt.AlignTop
                                    implicitWidth: 92; implicitHeight: 28; radius: 14
                                    opacity: catalogRow.busy ? 0.5 : 1.0
                                    readonly property bool hot: catalogArea.containsMouse && !catalogRow.busy
                                    color: hot ? Theme.accent : "transparent"
                                    border.color: hot ? Theme.focusRing : Theme.borderControl
                                    border.width: 1

                                    Text {
                                        anchors.centerIn: parent
                                        text: catalogRow.busy ? "UPDATING" : "REFRESH"
                                        color: catalogButton.hot ? Theme.textInverse : Theme.textSecondary
                                        font.pixelSize: 10; font.bold: true; font.letterSpacing: 1
                                    }

                                    MouseArea {
                                        id: catalogArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        enabled: !catalogRow.busy
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            catalogRow.failure = ""
                                            if (settingsRoot.api)
                                                settingsRoot.api.refreshCatalog()
                                        }
                                    }
                                }
                            }

                            // Every library game's SteamGridDB grid, banner and logo,
                            // downloaded again through a full scan. The old art stays
                            // on the cards until the new art is in, and stays for good
                            // where SteamGridDB sends nothing this time.
                            RowLayout {
                                id: artworkRow
                                Layout.fillWidth: true
                                Layout.maximumWidth: 420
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
                                    spacing: 3

                                    Text {
                                        text: "Artwork"
                                        color: Theme.textBody; font.pixelSize: 14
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
                                               ? Theme.caution : Theme.textMuted
                                        font.pixelSize: 12
                                        wrapMode: Text.WordWrap
                                    }
                                }

                                Rectangle {
                                    id: artworkButton
                                    readonly property bool padTarget: true
                                    function padActivate() { artworkRow.start() }
                                    Layout.alignment: Qt.AlignTop
                                    implicitWidth: 92; implicitHeight: 28; radius: 14
                                    opacity: artworkRow.busy ? 0.5 : 1.0
                                    readonly property bool hot: artworkArea.containsMouse && !artworkRow.busy
                                    color: hot ? Theme.accent : "transparent"
                                    border.color: hot ? Theme.focusRing : Theme.borderControl
                                    border.width: 1

                                    Text {
                                        anchors.centerIn: parent
                                        text: artworkRow.busy ? "UPDATING" : "REFRESH"
                                        color: artworkButton.hot ? Theme.textInverse : Theme.textSecondary
                                        font.pixelSize: 10; font.bold: true; font.letterSpacing: 1
                                    }

                                    MouseArea {
                                        id: artworkArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        enabled: !artworkRow.busy
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: artworkRow.start()
                                    }
                                }
                            }
                        }
                    }

                    // ── PAGE: UI ─────────────────────────────────────────────
                    ColumnLayout {
                        id: uiPage
                        spacing: 18

                        Text {
                            text: "GAME CARDS"
                            color: Theme.textFaint; font.pixelSize: 11; font.bold: true; font.letterSpacing: 2
                            opacity: settingsRoot.ghosted ? 0 : 1
                            Behavior on opacity { NumberAnimation { duration: 150 } }
                        }

                        // Library, Recommendations, Wishlist and Browse's
                        // results all follow it; the Browse rails do not. Held,
                        // it ghosts the panel (see `ghosted`) so the cards can be
                        // watched resizing, and it is saved once, on release.
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.maximumWidth: 420
                            spacing: 3

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 14

                                Text {
                                    Layout.fillWidth: true
                                    text: "Game card size"
                                    color: Theme.textBody; font.pixelSize: 14
                                    opacity: settingsRoot.ghosted ? 0 : 1
                                    Behavior on opacity { NumberAnimation { duration: 150 } }
                                }

                                // Stays readable while ghosted: it is the one
                                // thing worth reading mid-drag.
                                Text {
                                    text: Math.round(cardSizeSlider.value * 100) + "%"
                                    color: settingsRoot.ghosted ? Theme.ghostText : Theme.textSecondary
                                    font.pixelSize: 13; font.bold: true
                                    Behavior on color { ColorAnimation { duration: 150 } }
                                }
                            }

                            Text {
                                Layout.fillWidth: true
                                text: "How large the cover art is on Library, Recommendations, Wishlist "
                                      + "and Browse search results. 100% is the original size."
                                color: Theme.textMuted; font.pixelSize: 12
                                wrapMode: Text.WordWrap
                                opacity: settingsRoot.ghosted ? 0 : 1
                                Behavior on opacity { NumberAnimation { duration: 150 } }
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

                                Layout.fillWidth: true
                                Layout.topMargin: 10
                                implicitHeight: 24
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
                                        color: settingsRoot.ghosted ? "transparent" : Theme.accent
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
                        }

                        // The name and store mark under the Library, Favorites
                        // and Played covers. On by default: the art carries the
                        // card. Played and Favorites keep their caption line.
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.maximumWidth: 420
                            spacing: 14
                            opacity: settingsRoot.ghosted ? 0 : 1
                            Behavior on opacity { NumberAnimation { duration: 150 } }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 3

                                Text {
                                    text: "Hide game names"
                                    color: Theme.textBody; font.pixelSize: 14
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: "Drops the name and store logo below the Library, "
                                          + "Favorites and Played cards, leaving the cover art."
                                    color: Theme.textMuted; font.pixelSize: 12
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

                                Layout.alignment: Qt.AlignTop
                                padding: 0
                                implicitWidth: 52
                                implicitHeight: 30

                                Binding {
                                    target: hideTitlesSwitch
                                    property: "checked"
                                    value: settingsRoot.api ? settingsRoot.api.hideCardTitles : true
                                }

                                onToggled: {
                                    if (settingsRoot.api)
                                        settingsRoot.api.setHideCardTitles(hideTitlesSwitch.checked);
                                }

                                indicator: Rectangle {
                                    implicitWidth: 52
                                    implicitHeight: 30
                                    radius: height / 2
                                    color: hideTitlesSwitch.checked ? Theme.switchOnBg : Theme.bgSurface
                                    border.width: 1
                                    border.color: hideTitlesSwitch.checked
                                                  ? Theme.switchOn
                                                  : (hideTitlesSwitch.hovered ? Theme.borderControl : Theme.borderMuted)

                                    Behavior on color { ColorAnimation { duration: 150 } }
                                    Behavior on border.color { ColorAnimation { duration: 150 } }

                                    Rectangle {
                                        width: 22; height: 22
                                        radius: height / 2
                                        anchors.verticalCenter: parent.verticalCenter
                                        x: hideTitlesSwitch.checked ? parent.width - width - 4 : 4
                                        color: hideTitlesSwitch.checked ? Theme.switchOn : Theme.bgSwitchHandle

                                        Behavior on x { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                                        Behavior on color { ColorAnimation { duration: 150 } }
                                    }
                                }

                                contentItem: Item {}
                            }
                        }

                        Text {
                            Layout.topMargin: 12
                            text: "BROWSE"
                            color: Theme.textFaint; font.pixelSize: 11; font.bold: true; font.letterSpacing: 2
                            opacity: settingsRoot.ghosted ? 0 : 1
                            Behavior on opacity { NumberAnimation { duration: 150 } }
                        }

                        // The interest floor for all three Browse rails --
                        // newly announced, new releases and upcoming. On by
                        // default: without it they fill with placeholders.
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.maximumWidth: 420
                            spacing: 14
                            opacity: settingsRoot.ghosted ? 0 : 1
                            Behavior on opacity { NumberAnimation { duration: 150 } }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 3

                                Text {
                                    text: "Only hyped games"
                                    color: Theme.textBody; font.pixelSize: 14
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: "In Newly Announced, New Releases and Upcoming, "
                                          + "hides games few people on IGDB are following, "
                                          + "which are mostly placeholder listings."
                                    color: Theme.textMuted; font.pixelSize: 12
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

                                Layout.alignment: Qt.AlignTop
                                padding: 0
                                implicitWidth: 52
                                implicitHeight: 30

                                Binding {
                                    target: browseHypedSwitch
                                    property: "checked"
                                    value: settingsRoot.api ? settingsRoot.api.browseHypedOnly : true
                                }

                                onToggled: {
                                    if (settingsRoot.api)
                                        settingsRoot.api.setBrowseHypedOnly(browseHypedSwitch.checked);
                                }

                                indicator: Rectangle {
                                    implicitWidth: 52
                                    implicitHeight: 30
                                    radius: height / 2
                                    color: browseHypedSwitch.checked ? Theme.switchOnBg : Theme.bgSurface
                                    border.width: 1
                                    border.color: browseHypedSwitch.checked
                                                  ? Theme.switchOn
                                                  : (browseHypedSwitch.hovered ? Theme.borderControl : Theme.borderMuted)

                                    Behavior on color { ColorAnimation { duration: 150 } }
                                    Behavior on border.color { ColorAnimation { duration: 150 } }

                                    Rectangle {
                                        width: 22; height: 22
                                        radius: height / 2
                                        anchors.verticalCenter: parent.verticalCenter
                                        x: browseHypedSwitch.checked ? parent.width - width - 4 : 4
                                        color: browseHypedSwitch.checked ? Theme.switchOn : Theme.bgSwitchHandle

                                        Behavior on x { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                                        Behavior on color { ColorAnimation { duration: 150 } }
                                    }
                                }

                                contentItem: Item {}
                            }
                        }

                        // Holds the rows at the top of the page.
                        Item { Layout.fillHeight: true }
                    }

                    // ── PAGE: Directories ────────────────────────────────────
                    ColumnLayout {
                        spacing: 18

                        Text {
                            Layout.fillWidth: true
                            text: "Folders Vortex scans for locally installed games."
                            color: Theme.textMuted; font.pixelSize: 14
                            wrapMode: Text.WordWrap
                        }

                        // Directory list
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            color: Theme.bgSunken; radius: 10
                            border.color: Theme.borderQuiet; border.width: 1
                            clip: true

                            Text {
                                anchors.centerIn: parent
                                width: parent.width - 60
                                visible: dirList.count === 0
                                text: "No game folders configured yet.\nUse the button below to add one."
                                horizontalAlignment: Text.AlignHCenter
                                color: Theme.textFaint; font.pixelSize: 14
                                wrapMode: Text.WordWrap
                            }

                            ListView {
                                id: dirList
                                anchors.fill: parent
                                anchors.margins: 10
                                clip: true
                                spacing: 6

                                model: settingsRoot.api ? settingsRoot.api.localDirectories : []

                                ScrollBar.vertical: VortexScrollBar { }

                                delegate: Rectangle {
                                    id: dirRow
                                    required property string modelData
                                    required property int index

                                    readonly property bool armed: settingsRoot.armedIndex === dirRow.index
                                    readonly property bool padFocused:
                                        settingsRoot.padShowing && settingsRoot.padLevel === "page"
                                        && settingsRoot.padRow === dirRow.index

                                    width: dirList.width - 20
                                    height: 46; radius: 8
                                    color: dirRow.armed ? Theme.dangerBgSubtle : Theme.bgSurface
                                    border.width: 1
                                    border.color: dirRow.armed ? Theme.dangerBorder : "transparent"

                                    // Hover tracking only — the row itself is not clickable.
                                    MouseArea {
                                        id: rowHover
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        acceptedButtons: Qt.NoButton
                                    }

                                    Text {
                                        anchors { left: parent.left; leftMargin: 14; verticalCenter: parent.verticalCenter }
                                        text: (dirRow.index + 1) + "."
                                        color: Theme.textFaint; font.pixelSize: 13
                                    }

                                    Text {
                                        anchors {
                                            left: parent.left; leftMargin: 44
                                            right: parent.right; rightMargin: dirRow.armed ? 180 : 48
                                            verticalCenter: parent.verticalCenter
                                        }
                                        text: dirRow.modelData
                                        color: dirRow.armed ? Theme.textSecondary : Theme.textBody; font.pixelSize: 14
                                        elide: Text.ElideMiddle
                                    }

                                    // Confirm step — removing deletes artwork, so never one click.
                                    Row {
                                        anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                        spacing: 8
                                        visible: dirRow.armed

                                        Rectangle {
                                            width: 86; height: 28; radius: 14
                                            readonly property bool padChosen: dirRow.padFocused && settingsRoot.padArmedChoice === 0
                                            color: confirmArea.containsMouse || padChosen ? Theme.danger : Theme.dangerRest
                                            border.width: padChosen ? 2 : 0
                                            border.color: Theme.focusRing
                                            Text {
                                                anchors.centerIn: parent
                                                text: "REMOVE"
                                                color: Theme.textPrimary; font.pixelSize: 10; font.bold: true; font.letterSpacing: 1
                                            }
                                            MouseArea {
                                                id: confirmArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: settingsRoot.removeDirectory(dirRow.modelData)
                                            }
                                        }

                                        Rectangle {
                                            width: 74; height: 28; radius: 14
                                            readonly property bool padChosen: dirRow.padFocused && settingsRoot.padArmedChoice === 1
                                            color: cancelArea.containsMouse || padChosen ? Theme.bgEmphasis : "transparent"
                                            border.color: padChosen ? Theme.focusRing : Theme.borderControl
                                            border.width: padChosen ? 2 : 1
                                            Text {
                                                anchors.centerIn: parent
                                                text: "CANCEL"
                                                color: Theme.textSecondary; font.pixelSize: 10; font.bold: true; font.letterSpacing: 1
                                            }
                                            MouseArea {
                                                id: cancelArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: settingsRoot.armedIndex = -1
                                            }
                                        }
                                    }

                                    // Remove button
                                    Rectangle {
                                        anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                                        width: 26; height: 26; radius: 6
                                        visible: !dirRow.armed
                                        opacity: rowHover.containsMouse || removeArea.containsMouse
                                                 || dirRow.padFocused ? 1.0 : 0.35
                                        color: removeArea.containsMouse ? Theme.dangerRest : "transparent"

                                        Text {
                                            anchors.centerIn: parent
                                            text: "✕"
                                            color: removeArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                            font.pixelSize: 12
                                        }

                                        MouseArea {
                                            id: removeArea
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: settingsRoot.armedIndex = dirRow.index
                                        }
                                    }
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 15

                            Rectangle {
                                id: addDirButton
                                implicitWidth: 190; implicitHeight: 42; radius: 21
                                color: addDirArea.containsMouse ? Theme.accent : Theme.bgRaised
                                border.color: addDirArea.containsMouse ? Theme.focusRing : Theme.borderControl

                                Text {
                                    anchors.centerIn: parent
                                    text: "+ ADD DIRECTORY"
                                    font.pixelSize: 12; font.bold: true; font.letterSpacing: 1
                                    color: addDirArea.containsMouse ? Theme.textInverse : Theme.textSecondary
                                }

                                MouseArea {
                                    id: addDirArea
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: settingsRoot.requestAddDirectory()
                                }
                            }

                            Text {
                                Layout.fillWidth: true
                                text: settingsRoot.statusMessage
                                color: Theme.textMuted; font.pixelSize: 13
                                elide: Text.ElideRight
                            }
                        }
                    }

                    // ── PAGE: Emulators ──────────────────────────────────────
                    //
                    // The selected platform's emulators and game folders, a section
                    // per entry in emuPlatforms with only its own showing, and
                    // under it what they all share: finding and adding emulators,
                    // and the status line. README.md says which emulators and
                    // folders each platform takes.
                    Flickable {
                        id: emulatorsPage
                        onContentYChanged: settingsRoot.updateRing()
                        onContentHeightChanged: settingsRoot.showStatusLine()
                        onHeightChanged: settingsRoot.showStatusLine()
                        onMovementStarted: settingsRoot.statusWanted = false

                        clip: true
                        contentWidth: width
                        contentHeight: emulatorsColumn.height
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: VortexScrollBar { }

                        ColumnLayout {
                            id: emulatorsColumn
                            width: emulatorsPage.width - 14
                            spacing: 14

                            // ── Nintendo Switch: every emulator in use, with a default
                            // and a choice per game.
                            Rectangle {
                                visible: settingsRoot.emuPlatform === "switch"
                                Layout.fillWidth: true
                                // Tall enough for every emulator up to four rows;
                                // past that the list scrolls on its own.
                                Layout.preferredHeight: Math.min(268, Math.max(110, emuList.contentHeight + 20))
                                color: Theme.bgSunken; radius: 10
                                border.color: Theme.borderQuiet; border.width: 1
                                clip: true

                                Text {
                                    anchors.centerIn: parent
                                    width: parent.width - 60
                                    visible: emuList.count === 0
                                    text: settingsRoot.api && settingsRoot.api.switchScanning
                                          ? "Looking for emulators…"
                                          : "No Switch emulator set up yet.\nScan the folder it is in, or add its exe."
                                    horizontalAlignment: Text.AlignHCenter
                                    color: Theme.textFaint; font.pixelSize: 14
                                    wrapMode: Text.WordWrap
                                }

                                ListView {
                                    id: emuList
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    clip: true
                                    spacing: 6
                                    model: settingsRoot.api ? settingsRoot.api.switchEmulators : []
                                    ScrollBar.vertical: VortexScrollBar { }

                                    delegate: Rectangle {
                                        id: emuRow
                                        required property var modelData
                                        required property int index
                                        width: emuList.width - 20
                                        height: 56; radius: 8
                                        color: Theme.bgSurface

                                        Column {
                                            anchors {
                                                left: parent.left; leftMargin: 14
                                                right: emuButtons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: emuRow.modelData.brand
                                                      + (emuRow.modelData.version ? "  " + emuRow.modelData.version : "")
                                                color: Theme.textBody; font.pixelSize: 14; font.bold: true
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (emuRow.modelData.missing ? "Missing: " : "") + emuRow.modelData.exe
                                                color: emuRow.modelData.missing ? Theme.dangerText : Theme.textFaint
                                                font.pixelSize: 12
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: emuButtons
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            Rectangle {
                                                id: defaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultSwitchEmulator(emuRow.modelData.id)
                                                }
                                                readonly property bool isDefault: emuRow.modelData.isDefault === true
                                                width: 120; height: 28; radius: 14
                                                color: defaultPill.isDefault ? Theme.accent
                                                     : (defaultArea.containsMouse ? Theme.bgEmphasis : "transparent")
                                                border.color: defaultPill.isDefault ? Theme.focusRing : Theme.borderControl
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: defaultPill.isDefault ? "DEFAULT" : "MAKE DEFAULT"
                                                    color: defaultPill.isDefault ? Theme.textInverse : Theme.textSecondary
                                                    font.pixelSize: 10; font.bold: true; font.letterSpacing: 1
                                                }
                                                MouseArea {
                                                    id: defaultArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: defaultPill.padActivate()
                                                }
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            Rectangle {
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeSwitchEmulator(emuRow.modelData.id)
                                                }
                                                width: 28; height: 28; radius: 6
                                                color: emuRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: "✕"
                                                    color: emuRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                    font.pixelSize: 12
                                                }
                                                MouseArea {
                                                    id: emuRemoveArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: parent.padActivate()
                                                }
                                                ToolTip.visible: emuRemoveArea.containsMouse
                                                ToolTip.delay: 400
                                                ToolTip.text: "Remove from Vortex"
                                            }
                                        }
                                    }
                                }
                            }

                            // The folders the emulators' own configs list, read-only.
                            Column {
                                visible: settingsRoot.emuPlatform === "switch"
                                Layout.fillWidth: true
                                spacing: 4
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.switchRomFolders : []

                                Text {
                                    text: parent.folders.length === 0
                                          ? "No game folders yet. Add one in your emulator." : "Game folders:"
                                    color: Theme.textMuted; font.pixelSize: 13
                                }
                                Repeater {
                                    model: parent.folders
                                    delegate: Text {
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        text: "•  " + modelData.path + "   (" + modelData.from
                                              + (modelData.missing ? ", missing" : "") + ")"
                                        color: modelData.missing ? Theme.dangerText : Theme.textFaint
                                        font.pixelSize: 12
                                        elide: Text.ElideMiddle
                                    }
                                }
                            }

                            // ── Nintendo 3DS: Azahar, the one emulator Vortex
                            // starts 3DS games in, and the folders its config lists.
                            Column {
                                id: n3dsSection
                                visible: settingsRoot.emuPlatform === "3ds"
                                Layout.fillWidth: true
                                spacing: 6
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.n3dsEmulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.n3dsRomFolders : []

                                Text {
                                    visible: n3dsSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "Azahar is not set up yet. Scan the folder it is in, or add azahar.exe."
                                    color: Theme.textFaint; font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: n3dsSection.emulators
                                    delegate: Rectangle {
                                        id: n3dsRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56; radius: 8
                                        color: Theme.bgSurface
                                        border.color: Theme.borderQuiet; border.width: 1

                                        Column {
                                            anchors {
                                                left: parent.left; leftMargin: 14
                                                right: n3dsRemove.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: n3dsRow.modelData.brand
                                                      + (n3dsRow.modelData.version ? "  " + n3dsRow.modelData.version : "")
                                                color: Theme.textBody; font.pixelSize: 14; font.bold: true
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (n3dsRow.modelData.missing ? "Missing: " : "") + n3dsRow.modelData.exe
                                                color: n3dsRow.modelData.missing ? Theme.dangerText : Theme.textFaint
                                                font.pixelSize: 12
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        // Takes it out of Vortex only; nothing on disk is touched.
                                        Rectangle {
                                            id: n3dsRemove
                                            readonly property bool padTarget: true
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeN3dsEmulator()
                                            }
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            width: 28; height: 28; radius: 6
                                            color: n3dsRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                            Text {
                                                anchors.centerIn: parent
                                                text: "✕"
                                                color: n3dsRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                font.pixelSize: 12
                                            }
                                            MouseArea {
                                                id: n3dsRemoveArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: n3dsRemove.padActivate()
                                            }
                                            ToolTip.visible: n3dsRemoveArea.containsMouse
                                            ToolTip.delay: 400
                                            ToolTip.text: "Remove from Vortex"
                                        }
                                    }
                                }

                                Text {
                                    text: n3dsSection.folders.length === 0 ? "No game folders yet. Add one in Azahar." : "Game folders:"
                                    color: Theme.textMuted; font.pixelSize: 13
                                }
                                Repeater {
                                    model: n3dsSection.folders
                                    delegate: Text {
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        text: "•  " + modelData.path + "   (" + modelData.from
                                              + (modelData.missing ? ", missing" : "") + ")"
                                        color: modelData.missing ? Theme.dangerText : Theme.textFaint
                                        font.pixelSize: 12
                                        elide: Text.ElideMiddle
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
                                spacing: 6
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.dsEmulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.dsRomFolders : []

                                Text {
                                    visible: dsSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No DS emulator set up yet. Scan the folder melonDS, DeSmuME or RetroArch is in."
                                    color: Theme.textFaint; font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: dsSection.emulators
                                    delegate: Rectangle {
                                        id: dsRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56; radius: 8
                                        color: Theme.bgSurface
                                        border.color: Theme.borderQuiet; border.width: 1

                                        Column {
                                            anchors {
                                                left: parent.left; leftMargin: 14
                                                right: dsButtons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: dsRow.modelData.brand
                                                      + (dsRow.modelData.version ? "  " + dsRow.modelData.version : "")
                                                color: Theme.textBody; font.pixelSize: 14; font.bold: true
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (dsRow.modelData.missing ? "Missing: " : "")
                                                      + (dsRow.modelData.core ? dsRow.modelData.core : dsRow.modelData.exe)
                                                color: dsRow.modelData.missing ? Theme.dangerText : Theme.textFaint
                                                font.pixelSize: 12
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: dsButtons
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            Rectangle {
                                                id: dsDefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultDsEmulator(dsRow.modelData.id)
                                                }
                                                readonly property bool isDefault: dsRow.modelData.isDefault === true
                                                width: 120; height: 28; radius: 14
                                                color: dsDefaultPill.isDefault ? Theme.accent
                                                     : (dsDefaultArea.containsMouse ? Theme.bgEmphasis : "transparent")
                                                border.color: dsDefaultPill.isDefault ? Theme.focusRing : Theme.borderControl
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: dsDefaultPill.isDefault ? "DEFAULT" : "MAKE DEFAULT"
                                                    color: dsDefaultPill.isDefault ? Theme.textInverse : Theme.textSecondary
                                                    font.pixelSize: 10; font.bold: true; font.letterSpacing: 1
                                                }
                                                MouseArea {
                                                    id: dsDefaultArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: dsDefaultPill.padActivate()
                                                }
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            Rectangle {
                                                id: dsRemove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeDsEmulator(dsRow.modelData.id)
                                                }
                                                width: 28; height: 28; radius: 6
                                                color: dsRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: "✕"
                                                    color: dsRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                    font.pixelSize: 12
                                                }
                                                MouseArea {
                                                    id: dsRemoveArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: dsRemove.padActivate()
                                                }
                                                ToolTip.visible: dsRemoveArea.containsMouse
                                                ToolTip.delay: 400
                                                ToolTip.text: "Remove from Vortex"
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: dsSection.folders.length === 0 ? "No DS game folders yet." : "Game folders:"
                                    color: Theme.textMuted; font.pixelSize: 13
                                }
                                Repeater {
                                    model: dsSection.folders
                                    delegate: Item {
                                        id: dsFolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 24

                                        Text {
                                            anchors {
                                                left: parent.left
                                                right: dsFolderRemove.visible ? dsFolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: "•  " + dsFolderRow.modelData.path + "   ("
                                                  + (dsFolderRow.modelData.own ? "added here" : dsFolderRow.modelData.from)
                                                  + (dsFolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: dsFolderRow.modelData.missing ? Theme.dangerText
                                                 : dsFolderRow.modelData.own ? Theme.textBody : Theme.textFaint
                                            font.pixelSize: 12
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        Rectangle {
                                            id: dsFolderRemove
                                            visible: dsFolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeDsRomFolder(dsFolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            width: 24; height: 24; radius: 6
                                            color: dsFolderRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                            Text {
                                                anchors.centerIn: parent
                                                text: "✕"
                                                color: dsFolderRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                font.pixelSize: 11
                                            }
                                            MouseArea {
                                                id: dsFolderRemoveArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: dsFolderRemove.padActivate()
                                            }
                                            ToolTip.visible: dsFolderRemoveArea.containsMouse
                                            ToolTip.delay: 400
                                            ToolTip.text: "Stop looking in this folder"
                                        }
                                    }
                                }

                                Rectangle {
                                    readonly property bool padTarget: true
                                    function padActivate() { dsFolderDialog.open() }
                                    width: 190; height: 36; radius: 18
                                    color: addDsFolderArea.containsMouse ? Theme.accent : Theme.bgRaised
                                    border.color: addDsFolderArea.containsMouse ? Theme.focusRing : Theme.borderControl
                                    Text {
                                        anchors.centerIn: parent
                                        text: "+ ADD DS FOLDER…"
                                        font.pixelSize: 11; font.bold: true; font.letterSpacing: 1
                                        color: addDsFolderArea.containsMouse ? Theme.textInverse : Theme.textSecondary
                                    }
                                    MouseArea {
                                        id: addDsFolderArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: dsFolderDialog.open()
                                    }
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
                                spacing: 6
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.n64Emulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.n64RomFolders : []

                                Text {
                                    visible: n64Section.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No N64 emulator set up yet. Scan the folder Gopher64 or RetroArch is in. RetroArch needs its Mupen64Plus-Next or ParaLLEl N64 core."
                                    color: Theme.textFaint; font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: n64Section.emulators
                                    delegate: Rectangle {
                                        id: n64Row
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56; radius: 8
                                        color: Theme.bgSurface
                                        border.color: Theme.borderQuiet; border.width: 1

                                        Column {
                                            anchors {
                                                left: parent.left; leftMargin: 14
                                                right: n64Buttons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: n64Row.modelData.brand
                                                      + (n64Row.modelData.version ? "  " + n64Row.modelData.version : "")
                                                color: Theme.textBody; font.pixelSize: 14; font.bold: true
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (n64Row.modelData.missing ? "Missing: " : "")
                                                      + (n64Row.modelData.core ? n64Row.modelData.core : n64Row.modelData.exe)
                                                color: n64Row.modelData.missing ? Theme.dangerText : Theme.textFaint
                                                font.pixelSize: 12
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: n64Buttons
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            Rectangle {
                                                id: n64DefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultN64Emulator(n64Row.modelData.id)
                                                }
                                                readonly property bool isDefault: n64Row.modelData.isDefault === true
                                                width: 120; height: 28; radius: 14
                                                color: n64DefaultPill.isDefault ? Theme.accent
                                                     : (n64DefaultArea.containsMouse ? Theme.bgEmphasis : "transparent")
                                                border.color: n64DefaultPill.isDefault ? Theme.focusRing : Theme.borderControl
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: n64DefaultPill.isDefault ? "DEFAULT" : "MAKE DEFAULT"
                                                    color: n64DefaultPill.isDefault ? Theme.textInverse : Theme.textSecondary
                                                    font.pixelSize: 10; font.bold: true; font.letterSpacing: 1
                                                }
                                                MouseArea {
                                                    id: n64DefaultArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: n64DefaultPill.padActivate()
                                                }
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            Rectangle {
                                                id: n64Remove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeN64Emulator(n64Row.modelData.id)
                                                }
                                                width: 28; height: 28; radius: 6
                                                color: n64RemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: "✕"
                                                    color: n64RemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                    font.pixelSize: 12
                                                }
                                                MouseArea {
                                                    id: n64RemoveArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: n64Remove.padActivate()
                                                }
                                                ToolTip.visible: n64RemoveArea.containsMouse
                                                ToolTip.delay: 400
                                                ToolTip.text: "Remove from Vortex"
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: n64Section.folders.length === 0 ? "No N64 game folders yet." : "Game folders:"
                                    color: Theme.textMuted; font.pixelSize: 13
                                }
                                Repeater {
                                    model: n64Section.folders
                                    delegate: Item {
                                        id: n64FolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 24

                                        Text {
                                            anchors {
                                                left: parent.left
                                                right: n64FolderRemove.visible ? n64FolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: "•  " + n64FolderRow.modelData.path + "   ("
                                                  + (n64FolderRow.modelData.own ? "added here" : n64FolderRow.modelData.from)
                                                  + (n64FolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: n64FolderRow.modelData.missing ? Theme.dangerText
                                                 : n64FolderRow.modelData.own ? Theme.textBody : Theme.textFaint
                                            font.pixelSize: 12
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        Rectangle {
                                            id: n64FolderRemove
                                            visible: n64FolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeN64RomFolder(n64FolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            width: 24; height: 24; radius: 6
                                            color: n64FolderRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                            Text {
                                                anchors.centerIn: parent
                                                text: "✕"
                                                color: n64FolderRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                font.pixelSize: 11
                                            }
                                            MouseArea {
                                                id: n64FolderRemoveArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: n64FolderRemove.padActivate()
                                            }
                                            ToolTip.visible: n64FolderRemoveArea.containsMouse
                                            ToolTip.delay: 400
                                            ToolTip.text: "Stop looking in this folder"
                                        }
                                    }
                                }

                                Rectangle {
                                    readonly property bool padTarget: true
                                    function padActivate() { n64FolderDialog.open() }
                                    width: 190; height: 36; radius: 18
                                    color: addN64FolderArea.containsMouse ? Theme.accent : Theme.bgRaised
                                    border.color: addN64FolderArea.containsMouse ? Theme.focusRing : Theme.borderControl
                                    Text {
                                        anchors.centerIn: parent
                                        text: "+ ADD N64 FOLDER…"
                                        font.pixelSize: 11; font.bold: true; font.letterSpacing: 1
                                        color: addN64FolderArea.containsMouse ? Theme.textInverse : Theme.textSecondary
                                    }
                                    MouseArea {
                                        id: addN64FolderArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: n64FolderDialog.open()
                                    }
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
                                spacing: 6
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.nesEmulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.nesRomFolders : []

                                Text {
                                    visible: nesSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No NES emulator set up yet. Scan the folder Mesen or RetroArch is in. RetroArch needs its Mesen, Nestopia, FCEUmm or QuickNES core."
                                    color: Theme.textFaint; font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: nesSection.emulators
                                    delegate: Rectangle {
                                        id: nesRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56; radius: 8
                                        color: Theme.bgSurface
                                        border.color: Theme.borderQuiet; border.width: 1

                                        Column {
                                            anchors {
                                                left: parent.left; leftMargin: 14
                                                right: nesButtons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: nesRow.modelData.brand
                                                      + (nesRow.modelData.version ? "  " + nesRow.modelData.version : "")
                                                color: Theme.textBody; font.pixelSize: 14; font.bold: true
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (nesRow.modelData.missing ? "Missing: " : "")
                                                      + (nesRow.modelData.core ? nesRow.modelData.core : nesRow.modelData.exe)
                                                color: nesRow.modelData.missing ? Theme.dangerText : Theme.textFaint
                                                font.pixelSize: 12
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: nesButtons
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            Rectangle {
                                                id: nesDefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultNesEmulator(nesRow.modelData.id)
                                                }
                                                readonly property bool isDefault: nesRow.modelData.isDefault === true
                                                width: 120; height: 28; radius: 14
                                                color: nesDefaultPill.isDefault ? Theme.accent
                                                     : (nesDefaultArea.containsMouse ? Theme.bgEmphasis : "transparent")
                                                border.color: nesDefaultPill.isDefault ? Theme.focusRing : Theme.borderControl
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: nesDefaultPill.isDefault ? "DEFAULT" : "MAKE DEFAULT"
                                                    color: nesDefaultPill.isDefault ? Theme.textInverse : Theme.textSecondary
                                                    font.pixelSize: 10; font.bold: true; font.letterSpacing: 1
                                                }
                                                MouseArea {
                                                    id: nesDefaultArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: nesDefaultPill.padActivate()
                                                }
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            Rectangle {
                                                id: nesRemove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeNesEmulator(nesRow.modelData.id)
                                                }
                                                width: 28; height: 28; radius: 6
                                                color: nesRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: "✕"
                                                    color: nesRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                    font.pixelSize: 12
                                                }
                                                MouseArea {
                                                    id: nesRemoveArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: nesRemove.padActivate()
                                                }
                                                ToolTip.visible: nesRemoveArea.containsMouse
                                                ToolTip.delay: 400
                                                ToolTip.text: "Remove from Vortex"
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: nesSection.folders.length === 0 ? "No NES game folders yet." : "Game folders:"
                                    color: Theme.textMuted; font.pixelSize: 13
                                }
                                Repeater {
                                    model: nesSection.folders
                                    delegate: Item {
                                        id: nesFolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 24

                                        Text {
                                            anchors {
                                                left: parent.left
                                                right: nesFolderRemove.visible ? nesFolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: "•  " + nesFolderRow.modelData.path + "   ("
                                                  + (nesFolderRow.modelData.own ? "added here" : nesFolderRow.modelData.from)
                                                  + (nesFolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: nesFolderRow.modelData.missing ? Theme.dangerText
                                                 : nesFolderRow.modelData.own ? Theme.textBody : Theme.textFaint
                                            font.pixelSize: 12
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        Rectangle {
                                            id: nesFolderRemove
                                            visible: nesFolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeNesRomFolder(nesFolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            width: 24; height: 24; radius: 6
                                            color: nesFolderRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                            Text {
                                                anchors.centerIn: parent
                                                text: "✕"
                                                color: nesFolderRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                font.pixelSize: 11
                                            }
                                            MouseArea {
                                                id: nesFolderRemoveArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: nesFolderRemove.padActivate()
                                            }
                                            ToolTip.visible: nesFolderRemoveArea.containsMouse
                                            ToolTip.delay: 400
                                            ToolTip.text: "Stop looking in this folder"
                                        }
                                    }
                                }

                                Rectangle {
                                    readonly property bool padTarget: true
                                    function padActivate() { nesFolderDialog.open() }
                                    width: 190; height: 36; radius: 18
                                    color: addNesFolderArea.containsMouse ? Theme.accent : Theme.bgRaised
                                    border.color: addNesFolderArea.containsMouse ? Theme.focusRing : Theme.borderControl
                                    Text {
                                        anchors.centerIn: parent
                                        text: "+ ADD NES FOLDER…"
                                        font.pixelSize: 11; font.bold: true; font.letterSpacing: 1
                                        color: addNesFolderArea.containsMouse ? Theme.textInverse : Theme.textSecondary
                                    }
                                    MouseArea {
                                        id: addNesFolderArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: nesFolderDialog.open()
                                    }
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
                                spacing: 6
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.snesEmulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.snesRomFolders : []

                                Text {
                                    visible: snesSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No SNES emulator set up yet. Scan the folder Snes9x, bsnes, Mesen or RetroArch is in. RetroArch needs its Snes9x, bsnes, bsnes-hd beta or Mesen-S core."
                                    color: Theme.textFaint; font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: snesSection.emulators
                                    delegate: Rectangle {
                                        id: snesRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56; radius: 8
                                        color: Theme.bgSurface
                                        border.color: Theme.borderQuiet; border.width: 1

                                        Column {
                                            anchors {
                                                left: parent.left; leftMargin: 14
                                                right: snesButtons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: snesRow.modelData.brand
                                                      + (snesRow.modelData.version ? "  " + snesRow.modelData.version : "")
                                                color: Theme.textBody; font.pixelSize: 14; font.bold: true
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (snesRow.modelData.missing ? "Missing: " : "")
                                                      + (snesRow.modelData.core ? snesRow.modelData.core : snesRow.modelData.exe)
                                                color: snesRow.modelData.missing ? Theme.dangerText : Theme.textFaint
                                                font.pixelSize: 12
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: snesButtons
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            Rectangle {
                                                id: snesDefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultSnesEmulator(snesRow.modelData.id)
                                                }
                                                readonly property bool isDefault: snesRow.modelData.isDefault === true
                                                width: 120; height: 28; radius: 14
                                                color: snesDefaultPill.isDefault ? Theme.accent
                                                     : (snesDefaultArea.containsMouse ? Theme.bgEmphasis : "transparent")
                                                border.color: snesDefaultPill.isDefault ? Theme.focusRing : Theme.borderControl
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: snesDefaultPill.isDefault ? "DEFAULT" : "MAKE DEFAULT"
                                                    color: snesDefaultPill.isDefault ? Theme.textInverse : Theme.textSecondary
                                                    font.pixelSize: 10; font.bold: true; font.letterSpacing: 1
                                                }
                                                MouseArea {
                                                    id: snesDefaultArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: snesDefaultPill.padActivate()
                                                }
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            Rectangle {
                                                id: snesRemove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeSnesEmulator(snesRow.modelData.id)
                                                }
                                                width: 28; height: 28; radius: 6
                                                color: snesRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: "✕"
                                                    color: snesRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                    font.pixelSize: 12
                                                }
                                                MouseArea {
                                                    id: snesRemoveArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: snesRemove.padActivate()
                                                }
                                                ToolTip.visible: snesRemoveArea.containsMouse
                                                ToolTip.delay: 400
                                                ToolTip.text: "Remove from Vortex"
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: snesSection.folders.length === 0 ? "No SNES game folders yet." : "Game folders:"
                                    color: Theme.textMuted; font.pixelSize: 13
                                }
                                Repeater {
                                    model: snesSection.folders
                                    delegate: Item {
                                        id: snesFolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 24

                                        Text {
                                            anchors {
                                                left: parent.left
                                                right: snesFolderRemove.visible ? snesFolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: "•  " + snesFolderRow.modelData.path + "   ("
                                                  + (snesFolderRow.modelData.own ? "added here" : snesFolderRow.modelData.from)
                                                  + (snesFolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: snesFolderRow.modelData.missing ? Theme.dangerText
                                                 : snesFolderRow.modelData.own ? Theme.textBody : Theme.textFaint
                                            font.pixelSize: 12
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        Rectangle {
                                            id: snesFolderRemove
                                            visible: snesFolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeSnesRomFolder(snesFolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            width: 24; height: 24; radius: 6
                                            color: snesFolderRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                            Text {
                                                anchors.centerIn: parent
                                                text: "✕"
                                                color: snesFolderRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                font.pixelSize: 11
                                            }
                                            MouseArea {
                                                id: snesFolderRemoveArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: snesFolderRemove.padActivate()
                                            }
                                            ToolTip.visible: snesFolderRemoveArea.containsMouse
                                            ToolTip.delay: 400
                                            ToolTip.text: "Stop looking in this folder"
                                        }
                                    }
                                }

                                Rectangle {
                                    readonly property bool padTarget: true
                                    function padActivate() { snesFolderDialog.open() }
                                    width: 190; height: 36; radius: 18
                                    color: addSnesFolderArea.containsMouse ? Theme.accent : Theme.bgRaised
                                    border.color: addSnesFolderArea.containsMouse ? Theme.focusRing : Theme.borderControl
                                    Text {
                                        anchors.centerIn: parent
                                        text: "+ ADD SNES FOLDER…"
                                        font.pixelSize: 11; font.bold: true; font.letterSpacing: 1
                                        color: addSnesFolderArea.containsMouse ? Theme.textInverse : Theme.textSecondary
                                    }
                                    MouseArea {
                                        id: addSnesFolderArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: snesFolderDialog.open()
                                    }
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
                                spacing: 6
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.a2600Emulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.a2600RomFolders : []

                                Text {
                                    visible: a2600Section.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No Atari 2600 emulator set up yet. Scan the folder Stella or RetroArch is in. RetroArch needs its Stella core."
                                    color: Theme.textFaint; font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: a2600Section.emulators
                                    delegate: Rectangle {
                                        id: a2600Row
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56; radius: 8
                                        color: Theme.bgSurface
                                        border.color: Theme.borderQuiet; border.width: 1

                                        Column {
                                            anchors {
                                                left: parent.left; leftMargin: 14
                                                right: a2600Buttons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: a2600Row.modelData.brand
                                                      + (a2600Row.modelData.version ? "  " + a2600Row.modelData.version : "")
                                                color: Theme.textBody; font.pixelSize: 14; font.bold: true
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (a2600Row.modelData.missing ? "Missing: " : "")
                                                      + (a2600Row.modelData.core ? a2600Row.modelData.core : a2600Row.modelData.exe)
                                                color: a2600Row.modelData.missing ? Theme.dangerText : Theme.textFaint
                                                font.pixelSize: 12
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: a2600Buttons
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            Rectangle {
                                                id: a2600DefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultA2600Emulator(a2600Row.modelData.id)
                                                }
                                                readonly property bool isDefault: a2600Row.modelData.isDefault === true
                                                width: 120; height: 28; radius: 14
                                                color: a2600DefaultPill.isDefault ? Theme.accent
                                                     : (a2600DefaultArea.containsMouse ? Theme.bgEmphasis : "transparent")
                                                border.color: a2600DefaultPill.isDefault ? Theme.focusRing : Theme.borderControl
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: a2600DefaultPill.isDefault ? "DEFAULT" : "MAKE DEFAULT"
                                                    color: a2600DefaultPill.isDefault ? Theme.textInverse : Theme.textSecondary
                                                    font.pixelSize: 10; font.bold: true; font.letterSpacing: 1
                                                }
                                                MouseArea {
                                                    id: a2600DefaultArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: a2600DefaultPill.padActivate()
                                                }
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            Rectangle {
                                                id: a2600Remove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeA2600Emulator(a2600Row.modelData.id)
                                                }
                                                width: 28; height: 28; radius: 6
                                                color: a2600RemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: "✕"
                                                    color: a2600RemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                    font.pixelSize: 12
                                                }
                                                MouseArea {
                                                    id: a2600RemoveArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: a2600Remove.padActivate()
                                                }
                                                ToolTip.visible: a2600RemoveArea.containsMouse
                                                ToolTip.delay: 400
                                                ToolTip.text: "Remove from Vortex"
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: a2600Section.folders.length === 0 ? "No Atari 2600 game folders yet." : "Game folders:"
                                    color: Theme.textMuted; font.pixelSize: 13
                                }
                                Repeater {
                                    model: a2600Section.folders
                                    delegate: Item {
                                        id: a2600FolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 24

                                        Text {
                                            anchors {
                                                left: parent.left
                                                right: a2600FolderRemove.visible ? a2600FolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: "•  " + a2600FolderRow.modelData.path + "   ("
                                                  + (a2600FolderRow.modelData.own ? "added here" : a2600FolderRow.modelData.from)
                                                  + (a2600FolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: a2600FolderRow.modelData.missing ? Theme.dangerText
                                                 : a2600FolderRow.modelData.own ? Theme.textBody : Theme.textFaint
                                            font.pixelSize: 12
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        Rectangle {
                                            id: a2600FolderRemove
                                            visible: a2600FolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeA2600RomFolder(a2600FolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            width: 24; height: 24; radius: 6
                                            color: a2600FolderRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                            Text {
                                                anchors.centerIn: parent
                                                text: "✕"
                                                color: a2600FolderRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                font.pixelSize: 11
                                            }
                                            MouseArea {
                                                id: a2600FolderRemoveArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: a2600FolderRemove.padActivate()
                                            }
                                            ToolTip.visible: a2600FolderRemoveArea.containsMouse
                                            ToolTip.delay: 400
                                            ToolTip.text: "Stop looking in this folder"
                                        }
                                    }
                                }

                                Rectangle {
                                    readonly property bool padTarget: true
                                    function padActivate() { a2600FolderDialog.open() }
                                    width: 190; height: 36; radius: 18
                                    color: addA2600FolderArea.containsMouse ? Theme.accent : Theme.bgRaised
                                    border.color: addA2600FolderArea.containsMouse ? Theme.focusRing : Theme.borderControl
                                    Text {
                                        anchors.centerIn: parent
                                        text: "+ ADD ATARI 2600 FOLDER…"
                                        font.pixelSize: 11; font.bold: true; font.letterSpacing: 1
                                        color: addA2600FolderArea.containsMouse ? Theme.textInverse : Theme.textSecondary
                                    }
                                    MouseArea {
                                        id: addA2600FolderArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: a2600FolderDialog.open()
                                    }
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
                                spacing: 6
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.a5200Emulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.a5200RomFolders : []

                                Text {
                                    visible: a5200Section.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No Atari 5200 emulator set up yet. Scan the folder Altirra or RetroArch is in. RetroArch needs its a5200 core."
                                    color: Theme.textFaint; font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: a5200Section.emulators
                                    delegate: Rectangle {
                                        id: a5200Row
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56; radius: 8
                                        color: Theme.bgSurface
                                        border.color: Theme.borderQuiet; border.width: 1

                                        Column {
                                            anchors {
                                                left: parent.left; leftMargin: 14
                                                right: a5200Buttons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: a5200Row.modelData.brand
                                                      + (a5200Row.modelData.version ? "  " + a5200Row.modelData.version : "")
                                                color: Theme.textBody; font.pixelSize: 14; font.bold: true
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (a5200Row.modelData.missing ? "Missing: " : "")
                                                      + (a5200Row.modelData.core ? a5200Row.modelData.core : a5200Row.modelData.exe)
                                                color: a5200Row.modelData.missing ? Theme.dangerText : Theme.textFaint
                                                font.pixelSize: 12
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: a5200Buttons
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            Rectangle {
                                                id: a5200DefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultA5200Emulator(a5200Row.modelData.id)
                                                }
                                                readonly property bool isDefault: a5200Row.modelData.isDefault === true
                                                width: 120; height: 28; radius: 14
                                                color: a5200DefaultPill.isDefault ? Theme.accent
                                                     : (a5200DefaultArea.containsMouse ? Theme.bgEmphasis : "transparent")
                                                border.color: a5200DefaultPill.isDefault ? Theme.focusRing : Theme.borderControl
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: a5200DefaultPill.isDefault ? "DEFAULT" : "MAKE DEFAULT"
                                                    color: a5200DefaultPill.isDefault ? Theme.textInverse : Theme.textSecondary
                                                    font.pixelSize: 10; font.bold: true; font.letterSpacing: 1
                                                }
                                                MouseArea {
                                                    id: a5200DefaultArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: a5200DefaultPill.padActivate()
                                                }
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            Rectangle {
                                                id: a5200Remove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeA5200Emulator(a5200Row.modelData.id)
                                                }
                                                width: 28; height: 28; radius: 6
                                                color: a5200RemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: "✕"
                                                    color: a5200RemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                    font.pixelSize: 12
                                                }
                                                MouseArea {
                                                    id: a5200RemoveArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: a5200Remove.padActivate()
                                                }
                                                ToolTip.visible: a5200RemoveArea.containsMouse
                                                ToolTip.delay: 400
                                                ToolTip.text: "Remove from Vortex"
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: a5200Section.folders.length === 0 ? "No Atari 5200 game folders yet." : "Game folders:"
                                    color: Theme.textMuted; font.pixelSize: 13
                                }
                                Repeater {
                                    model: a5200Section.folders
                                    delegate: Item {
                                        id: a5200FolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 24

                                        Text {
                                            anchors {
                                                left: parent.left
                                                right: a5200FolderRemove.visible ? a5200FolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: "•  " + a5200FolderRow.modelData.path + "   ("
                                                  + (a5200FolderRow.modelData.own ? "added here" : a5200FolderRow.modelData.from)
                                                  + (a5200FolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: a5200FolderRow.modelData.missing ? Theme.dangerText
                                                 : a5200FolderRow.modelData.own ? Theme.textBody : Theme.textFaint
                                            font.pixelSize: 12
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        Rectangle {
                                            id: a5200FolderRemove
                                            visible: a5200FolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeA5200RomFolder(a5200FolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            width: 24; height: 24; radius: 6
                                            color: a5200FolderRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                            Text {
                                                anchors.centerIn: parent
                                                text: "✕"
                                                color: a5200FolderRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                font.pixelSize: 11
                                            }
                                            MouseArea {
                                                id: a5200FolderRemoveArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: a5200FolderRemove.padActivate()
                                            }
                                            ToolTip.visible: a5200FolderRemoveArea.containsMouse
                                            ToolTip.delay: 400
                                            ToolTip.text: "Stop looking in this folder"
                                        }
                                    }
                                }

                                Rectangle {
                                    readonly property bool padTarget: true
                                    function padActivate() { a5200FolderDialog.open() }
                                    width: 190; height: 36; radius: 18
                                    color: addA5200FolderArea.containsMouse ? Theme.accent : Theme.bgRaised
                                    border.color: addA5200FolderArea.containsMouse ? Theme.focusRing : Theme.borderControl
                                    Text {
                                        anchors.centerIn: parent
                                        text: "+ ADD ATARI 5200 FOLDER…"
                                        font.pixelSize: 11; font.bold: true; font.letterSpacing: 1
                                        color: addA5200FolderArea.containsMouse ? Theme.textInverse : Theme.textSecondary
                                    }
                                    MouseArea {
                                        id: addA5200FolderArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: a5200FolderDialog.open()
                                    }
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
                                spacing: 6
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.a7800Emulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.a7800RomFolders : []

                                Text {
                                    visible: a7800Section.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No Atari 7800 emulator set up yet. Scan the folder A7800 or RetroArch is in. RetroArch needs its ProSystem core."
                                    color: Theme.textFaint; font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: a7800Section.emulators
                                    delegate: Rectangle {
                                        id: a7800Row
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56; radius: 8
                                        color: Theme.bgSurface
                                        border.color: Theme.borderQuiet; border.width: 1

                                        Column {
                                            anchors {
                                                left: parent.left; leftMargin: 14
                                                right: a7800Buttons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: a7800Row.modelData.brand
                                                      + (a7800Row.modelData.version ? "  " + a7800Row.modelData.version : "")
                                                color: Theme.textBody; font.pixelSize: 14; font.bold: true
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (a7800Row.modelData.missing ? "Missing: " : "")
                                                      + (a7800Row.modelData.core ? a7800Row.modelData.core : a7800Row.modelData.exe)
                                                color: a7800Row.modelData.missing ? Theme.dangerText : Theme.textFaint
                                                font.pixelSize: 12
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: a7800Buttons
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            Rectangle {
                                                id: a7800DefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultA7800Emulator(a7800Row.modelData.id)
                                                }
                                                readonly property bool isDefault: a7800Row.modelData.isDefault === true
                                                width: 120; height: 28; radius: 14
                                                color: a7800DefaultPill.isDefault ? Theme.accent
                                                     : (a7800DefaultArea.containsMouse ? Theme.bgEmphasis : "transparent")
                                                border.color: a7800DefaultPill.isDefault ? Theme.focusRing : Theme.borderControl
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: a7800DefaultPill.isDefault ? "DEFAULT" : "MAKE DEFAULT"
                                                    color: a7800DefaultPill.isDefault ? Theme.textInverse : Theme.textSecondary
                                                    font.pixelSize: 10; font.bold: true; font.letterSpacing: 1
                                                }
                                                MouseArea {
                                                    id: a7800DefaultArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: a7800DefaultPill.padActivate()
                                                }
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            Rectangle {
                                                id: a7800Remove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeA7800Emulator(a7800Row.modelData.id)
                                                }
                                                width: 28; height: 28; radius: 6
                                                color: a7800RemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: "✕"
                                                    color: a7800RemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                    font.pixelSize: 12
                                                }
                                                MouseArea {
                                                    id: a7800RemoveArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: a7800Remove.padActivate()
                                                }
                                                ToolTip.visible: a7800RemoveArea.containsMouse
                                                ToolTip.delay: 400
                                                ToolTip.text: "Remove from Vortex"
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: a7800Section.folders.length === 0 ? "No Atari 7800 game folders yet." : "Game folders:"
                                    color: Theme.textMuted; font.pixelSize: 13
                                }
                                Repeater {
                                    model: a7800Section.folders
                                    delegate: Item {
                                        id: a7800FolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 24

                                        Text {
                                            anchors {
                                                left: parent.left
                                                right: a7800FolderRemove.visible ? a7800FolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: "•  " + a7800FolderRow.modelData.path + "   ("
                                                  + (a7800FolderRow.modelData.own ? "added here" : a7800FolderRow.modelData.from)
                                                  + (a7800FolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: a7800FolderRow.modelData.missing ? Theme.dangerText
                                                 : a7800FolderRow.modelData.own ? Theme.textBody : Theme.textFaint
                                            font.pixelSize: 12
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        Rectangle {
                                            id: a7800FolderRemove
                                            visible: a7800FolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeA7800RomFolder(a7800FolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            width: 24; height: 24; radius: 6
                                            color: a7800FolderRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                            Text {
                                                anchors.centerIn: parent
                                                text: "✕"
                                                color: a7800FolderRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                font.pixelSize: 11
                                            }
                                            MouseArea {
                                                id: a7800FolderRemoveArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: a7800FolderRemove.padActivate()
                                            }
                                            ToolTip.visible: a7800FolderRemoveArea.containsMouse
                                            ToolTip.delay: 400
                                            ToolTip.text: "Stop looking in this folder"
                                        }
                                    }
                                }

                                Rectangle {
                                    readonly property bool padTarget: true
                                    function padActivate() { a7800FolderDialog.open() }
                                    width: 190; height: 36; radius: 18
                                    color: addA7800FolderArea.containsMouse ? Theme.accent : Theme.bgRaised
                                    border.color: addA7800FolderArea.containsMouse ? Theme.focusRing : Theme.borderControl
                                    Text {
                                        anchors.centerIn: parent
                                        text: "+ ADD ATARI 7800 FOLDER…"
                                        font.pixelSize: 11; font.bold: true; font.letterSpacing: 1
                                        color: addA7800FolderArea.containsMouse ? Theme.textInverse : Theme.textSecondary
                                    }
                                    MouseArea {
                                        id: addA7800FolderArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: a7800FolderDialog.open()
                                    }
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
                                spacing: 6
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.jaguarEmulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.jaguarRomFolders : []

                                Text {
                                    visible: jaguarSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No Atari Jaguar emulator set up yet. Scan the folder BigPEmu or RetroArch is in. RetroArch needs its Virtual Jaguar core."
                                    color: Theme.textFaint; font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: jaguarSection.emulators
                                    delegate: Rectangle {
                                        id: jaguarRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56; radius: 8
                                        color: Theme.bgSurface
                                        border.color: Theme.borderQuiet; border.width: 1

                                        Column {
                                            anchors {
                                                left: parent.left; leftMargin: 14
                                                right: jaguarButtons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: jaguarRow.modelData.brand
                                                      + (jaguarRow.modelData.version ? "  " + jaguarRow.modelData.version : "")
                                                color: Theme.textBody; font.pixelSize: 14; font.bold: true
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (jaguarRow.modelData.missing ? "Missing: " : "")
                                                      + (jaguarRow.modelData.core ? jaguarRow.modelData.core : jaguarRow.modelData.exe)
                                                color: jaguarRow.modelData.missing ? Theme.dangerText : Theme.textFaint
                                                font.pixelSize: 12
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: jaguarButtons
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            Rectangle {
                                                id: jaguarDefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultJaguarEmulator(jaguarRow.modelData.id)
                                                }
                                                readonly property bool isDefault: jaguarRow.modelData.isDefault === true
                                                width: 120; height: 28; radius: 14
                                                color: jaguarDefaultPill.isDefault ? Theme.accent
                                                     : (jaguarDefaultArea.containsMouse ? Theme.bgEmphasis : "transparent")
                                                border.color: jaguarDefaultPill.isDefault ? Theme.focusRing : Theme.borderControl
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: jaguarDefaultPill.isDefault ? "DEFAULT" : "MAKE DEFAULT"
                                                    color: jaguarDefaultPill.isDefault ? Theme.textInverse : Theme.textSecondary
                                                    font.pixelSize: 10; font.bold: true; font.letterSpacing: 1
                                                }
                                                MouseArea {
                                                    id: jaguarDefaultArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: jaguarDefaultPill.padActivate()
                                                }
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            Rectangle {
                                                id: jaguarRemove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeJaguarEmulator(jaguarRow.modelData.id)
                                                }
                                                width: 28; height: 28; radius: 6
                                                color: jaguarRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: "✕"
                                                    color: jaguarRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                    font.pixelSize: 12
                                                }
                                                MouseArea {
                                                    id: jaguarRemoveArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: jaguarRemove.padActivate()
                                                }
                                                ToolTip.visible: jaguarRemoveArea.containsMouse
                                                ToolTip.delay: 400
                                                ToolTip.text: "Remove from Vortex"
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: jaguarSection.folders.length === 0 ? "No Atari Jaguar game folders yet." : "Game folders:"
                                    color: Theme.textMuted; font.pixelSize: 13
                                }
                                Repeater {
                                    model: jaguarSection.folders
                                    delegate: Item {
                                        id: jaguarFolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 24

                                        Text {
                                            anchors {
                                                left: parent.left
                                                right: jaguarFolderRemove.visible ? jaguarFolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: "•  " + jaguarFolderRow.modelData.path + "   ("
                                                  + (jaguarFolderRow.modelData.own ? "added here" : jaguarFolderRow.modelData.from)
                                                  + (jaguarFolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: jaguarFolderRow.modelData.missing ? Theme.dangerText
                                                 : jaguarFolderRow.modelData.own ? Theme.textBody : Theme.textFaint
                                            font.pixelSize: 12
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        Rectangle {
                                            id: jaguarFolderRemove
                                            visible: jaguarFolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeJaguarRomFolder(jaguarFolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            width: 24; height: 24; radius: 6
                                            color: jaguarFolderRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                            Text {
                                                anchors.centerIn: parent
                                                text: "✕"
                                                color: jaguarFolderRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                font.pixelSize: 11
                                            }
                                            MouseArea {
                                                id: jaguarFolderRemoveArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: jaguarFolderRemove.padActivate()
                                            }
                                            ToolTip.visible: jaguarFolderRemoveArea.containsMouse
                                            ToolTip.delay: 400
                                            ToolTip.text: "Stop looking in this folder"
                                        }
                                    }
                                }

                                Rectangle {
                                    readonly property bool padTarget: true
                                    function padActivate() { jaguarFolderDialog.open() }
                                    width: 220; height: 36; radius: 18
                                    color: addJaguarFolderArea.containsMouse ? Theme.accent : Theme.bgRaised
                                    border.color: addJaguarFolderArea.containsMouse ? Theme.focusRing : Theme.borderControl
                                    Text {
                                        anchors.centerIn: parent
                                        text: "+ ADD ATARI JAGUAR FOLDER…"
                                        font.pixelSize: 11; font.bold: true; font.letterSpacing: 1
                                        color: addJaguarFolderArea.containsMouse ? Theme.textInverse : Theme.textSecondary
                                    }
                                    MouseArea {
                                        id: addJaguarFolderArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: jaguarFolderDialog.open()
                                    }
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
                                spacing: 6
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.genesisEmulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.genesisRomFolders : []

                                Text {
                                    visible: genesisSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No Sega emulator set up yet. Scan the folder BlastEm, ares, Kega Fusion or RetroArch is in. RetroArch needs its Genesis Plus GX, PicoDrive or BlastEm core."
                                    color: Theme.textFaint; font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: genesisSection.emulators
                                    delegate: Rectangle {
                                        id: genesisRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56; radius: 8
                                        color: Theme.bgSurface
                                        border.color: Theme.borderQuiet; border.width: 1

                                        Column {
                                            anchors {
                                                left: parent.left; leftMargin: 14
                                                right: genesisButtons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: genesisRow.modelData.brand
                                                      + (genesisRow.modelData.version ? "  " + genesisRow.modelData.version : "")
                                                color: Theme.textBody; font.pixelSize: 14; font.bold: true
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (genesisRow.modelData.missing ? "Missing: " : "")
                                                      + (genesisRow.modelData.core ? genesisRow.modelData.core : genesisRow.modelData.exe)
                                                color: genesisRow.modelData.missing ? Theme.dangerText : Theme.textFaint
                                                font.pixelSize: 12
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: genesisButtons
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            // One default per console, for the consoles it plays.
                                            Repeater {
                                                model: genesisRow.modelData.plays
                                                delegate: Rectangle {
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
                                                    width: genesisDefaultPill.isDefault ? 108 : 48; height: 28; radius: 14
                                                    color: genesisDefaultPill.isDefault ? Theme.accent
                                                         : (genesisDefaultArea.containsMouse ? Theme.bgEmphasis : "transparent")
                                                    border.color: genesisDefaultPill.isDefault ? Theme.focusRing : Theme.borderControl
                                                    Text {
                                                        anchors.centerIn: parent
                                                        text: genesisDefaultPill.mark + (genesisDefaultPill.isDefault ? " DEFAULT" : "")
                                                        color: genesisDefaultPill.isDefault ? Theme.textInverse : Theme.textSecondary
                                                        font.pixelSize: 10; font.bold: true; font.letterSpacing: 1
                                                    }
                                                    MouseArea {
                                                        id: genesisDefaultArea
                                                        anchors.fill: parent
                                                        hoverEnabled: true
                                                        cursorShape: Qt.PointingHandCursor
                                                        onClicked: genesisDefaultPill.padActivate()
                                                    }
                                                    ToolTip.visible: genesisDefaultArea.containsMouse
                                                    ToolTip.delay: 400
                                                    ToolTip.text: genesisDefaultPill.isDefault
                                                                  ? "The emulator " + genesisDefaultPill.modelData + " games start in"
                                                                  : "Make this the default for " + genesisDefaultPill.modelData + " games"
                                                }
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            Rectangle {
                                                id: genesisRemove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeGenesisEmulator(genesisRow.modelData.id)
                                                }
                                                width: 28; height: 28; radius: 6
                                                color: genesisRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: "✕"
                                                    color: genesisRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                    font.pixelSize: 12
                                                }
                                                MouseArea {
                                                    id: genesisRemoveArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: genesisRemove.padActivate()
                                                }
                                                ToolTip.visible: genesisRemoveArea.containsMouse
                                                ToolTip.delay: 400
                                                ToolTip.text: "Remove from Vortex"
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: genesisSection.folders.length === 0 ? "No Genesis, 32X or Sega CD game folders yet." : "Game folders:"
                                    color: Theme.textMuted; font.pixelSize: 13
                                }
                                Repeater {
                                    model: genesisSection.folders
                                    delegate: Item {
                                        id: genesisFolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 24

                                        Text {
                                            anchors {
                                                left: parent.left
                                                right: genesisFolderRemove.visible ? genesisFolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: "•  " + genesisFolderRow.modelData.path + "   ("
                                                  + (genesisFolderRow.modelData.own ? "added here" : genesisFolderRow.modelData.from)
                                                  + (genesisFolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: genesisFolderRow.modelData.missing ? Theme.dangerText
                                                 : genesisFolderRow.modelData.own ? Theme.textBody : Theme.textFaint
                                            font.pixelSize: 12
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        Rectangle {
                                            id: genesisFolderRemove
                                            visible: genesisFolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeGenesisRomFolder(genesisFolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            width: 24; height: 24; radius: 6
                                            color: genesisFolderRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                            Text {
                                                anchors.centerIn: parent
                                                text: "✕"
                                                color: genesisFolderRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                font.pixelSize: 11
                                            }
                                            MouseArea {
                                                id: genesisFolderRemoveArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: genesisFolderRemove.padActivate()
                                            }
                                            ToolTip.visible: genesisFolderRemoveArea.containsMouse
                                            ToolTip.delay: 400
                                            ToolTip.text: "Stop looking in this folder"
                                        }
                                    }
                                }

                                Rectangle {
                                    readonly property bool padTarget: true
                                    function padActivate() { genesisFolderDialog.open() }
                                    width: 220; height: 36; radius: 18
                                    color: addGenesisFolderArea.containsMouse ? Theme.accent : Theme.bgRaised
                                    border.color: addGenesisFolderArea.containsMouse ? Theme.focusRing : Theme.borderControl
                                    Text {
                                        anchors.centerIn: parent
                                        text: "+ ADD SEGA FOLDER…"
                                        font.pixelSize: 11; font.bold: true; font.letterSpacing: 1
                                        color: addGenesisFolderArea.containsMouse ? Theme.textInverse : Theme.textSecondary
                                    }
                                    MouseArea {
                                        id: addGenesisFolderArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: genesisFolderDialog.open()
                                    }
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
                                spacing: 6
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.saturnEmulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.saturnRomFolders : []

                                Text {
                                    visible: saturnSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No Saturn emulator set up yet. Scan the folder Ymir, YabaSanshiro, Mednafen or RetroArch is in. RetroArch needs its Beetle Saturn, YabaSanshiro, Yabause or Kronos core."
                                    color: Theme.textFaint; font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: saturnSection.emulators
                                    delegate: Rectangle {
                                        id: saturnRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56; radius: 8
                                        color: Theme.bgSurface
                                        border.color: Theme.borderQuiet; border.width: 1

                                        Column {
                                            anchors {
                                                left: parent.left; leftMargin: 14
                                                right: saturnButtons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: saturnRow.modelData.brand
                                                      + (saturnRow.modelData.version ? "  " + saturnRow.modelData.version : "")
                                                color: Theme.textBody; font.pixelSize: 14; font.bold: true
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (saturnRow.modelData.missing ? "Missing: " : "")
                                                      + (saturnRow.modelData.core ? saturnRow.modelData.core : saturnRow.modelData.exe)
                                                color: saturnRow.modelData.missing ? Theme.dangerText : Theme.textFaint
                                                font.pixelSize: 12
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: saturnButtons
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            Rectangle {
                                                id: saturnDefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultSaturnEmulator(saturnRow.modelData.id)
                                                }
                                                readonly property bool isDefault: saturnRow.modelData.isDefault === true
                                                width: 120; height: 28; radius: 14
                                                color: saturnDefaultPill.isDefault ? Theme.accent
                                                     : (saturnDefaultArea.containsMouse ? Theme.bgEmphasis : "transparent")
                                                border.color: saturnDefaultPill.isDefault ? Theme.focusRing : Theme.borderControl
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: saturnDefaultPill.isDefault ? "DEFAULT" : "MAKE DEFAULT"
                                                    color: saturnDefaultPill.isDefault ? Theme.textInverse : Theme.textSecondary
                                                    font.pixelSize: 10; font.bold: true; font.letterSpacing: 1
                                                }
                                                MouseArea {
                                                    id: saturnDefaultArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: saturnDefaultPill.padActivate()
                                                }
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            Rectangle {
                                                id: saturnRemove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeSaturnEmulator(saturnRow.modelData.id)
                                                }
                                                width: 28; height: 28; radius: 6
                                                color: saturnRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: "✕"
                                                    color: saturnRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                    font.pixelSize: 12
                                                }
                                                MouseArea {
                                                    id: saturnRemoveArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: saturnRemove.padActivate()
                                                }
                                                ToolTip.visible: saturnRemoveArea.containsMouse
                                                ToolTip.delay: 400
                                                ToolTip.text: "Remove from Vortex"
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: saturnSection.folders.length === 0 ? "No Saturn game folders yet." : "Game folders:"
                                    color: Theme.textMuted; font.pixelSize: 13
                                }
                                Repeater {
                                    model: saturnSection.folders
                                    delegate: Item {
                                        id: saturnFolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 24

                                        Text {
                                            anchors {
                                                left: parent.left
                                                right: saturnFolderRemove.visible ? saturnFolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: "•  " + saturnFolderRow.modelData.path + "   ("
                                                  + (saturnFolderRow.modelData.own ? "added here" : saturnFolderRow.modelData.from)
                                                  + (saturnFolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: saturnFolderRow.modelData.missing ? Theme.dangerText
                                                 : saturnFolderRow.modelData.own ? Theme.textBody : Theme.textFaint
                                            font.pixelSize: 12
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        Rectangle {
                                            id: saturnFolderRemove
                                            visible: saturnFolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeSaturnRomFolder(saturnFolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            width: 24; height: 24; radius: 6
                                            color: saturnFolderRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                            Text {
                                                anchors.centerIn: parent
                                                text: "✕"
                                                color: saturnFolderRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                font.pixelSize: 11
                                            }
                                            MouseArea {
                                                id: saturnFolderRemoveArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: saturnFolderRemove.padActivate()
                                            }
                                            ToolTip.visible: saturnFolderRemoveArea.containsMouse
                                            ToolTip.delay: 400
                                            ToolTip.text: "Stop looking in this folder"
                                        }
                                    }
                                }

                                Rectangle {
                                    readonly property bool padTarget: true
                                    function padActivate() { saturnFolderDialog.open() }
                                    width: 190; height: 36; radius: 18
                                    color: addSaturnFolderArea.containsMouse ? Theme.accent : Theme.bgRaised
                                    border.color: addSaturnFolderArea.containsMouse ? Theme.focusRing : Theme.borderControl
                                    Text {
                                        anchors.centerIn: parent
                                        text: "+ ADD SATURN FOLDER…"
                                        font.pixelSize: 11; font.bold: true; font.letterSpacing: 1
                                        color: addSaturnFolderArea.containsMouse ? Theme.textInverse : Theme.textSecondary
                                    }
                                    MouseArea {
                                        id: addSaturnFolderArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: saturnFolderDialog.open()
                                    }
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
                                spacing: 6
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.dreamcastEmulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.dreamcastRomFolders : []

                                Text {
                                    visible: dreamcastSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No Dreamcast emulator set up yet. Scan the folder Flycast or RetroArch is in. RetroArch needs its Flycast core."
                                    color: Theme.textFaint; font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: dreamcastSection.emulators
                                    delegate: Rectangle {
                                        id: dreamcastRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56; radius: 8
                                        color: Theme.bgSurface
                                        border.color: Theme.borderQuiet; border.width: 1

                                        Column {
                                            anchors {
                                                left: parent.left; leftMargin: 14
                                                right: dreamcastButtons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: dreamcastRow.modelData.brand
                                                      + (dreamcastRow.modelData.version ? "  " + dreamcastRow.modelData.version : "")
                                                color: Theme.textBody; font.pixelSize: 14; font.bold: true
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (dreamcastRow.modelData.missing ? "Missing: " : "")
                                                      + (dreamcastRow.modelData.core ? dreamcastRow.modelData.core : dreamcastRow.modelData.exe)
                                                color: dreamcastRow.modelData.missing ? Theme.dangerText : Theme.textFaint
                                                font.pixelSize: 12
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: dreamcastButtons
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            Rectangle {
                                                id: dreamcastDefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultDreamcastEmulator(dreamcastRow.modelData.id)
                                                }
                                                readonly property bool isDefault: dreamcastRow.modelData.isDefault === true
                                                width: 120; height: 28; radius: 14
                                                color: dreamcastDefaultPill.isDefault ? Theme.accent
                                                     : (dreamcastDefaultArea.containsMouse ? Theme.bgEmphasis : "transparent")
                                                border.color: dreamcastDefaultPill.isDefault ? Theme.focusRing : Theme.borderControl
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: dreamcastDefaultPill.isDefault ? "DEFAULT" : "MAKE DEFAULT"
                                                    color: dreamcastDefaultPill.isDefault ? Theme.textInverse : Theme.textSecondary
                                                    font.pixelSize: 10; font.bold: true; font.letterSpacing: 1
                                                }
                                                MouseArea {
                                                    id: dreamcastDefaultArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: dreamcastDefaultPill.padActivate()
                                                }
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            Rectangle {
                                                id: dreamcastRemove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeDreamcastEmulator(dreamcastRow.modelData.id)
                                                }
                                                width: 28; height: 28; radius: 6
                                                color: dreamcastRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: "✕"
                                                    color: dreamcastRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                    font.pixelSize: 12
                                                }
                                                MouseArea {
                                                    id: dreamcastRemoveArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: dreamcastRemove.padActivate()
                                                }
                                                ToolTip.visible: dreamcastRemoveArea.containsMouse
                                                ToolTip.delay: 400
                                                ToolTip.text: "Remove from Vortex"
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: dreamcastSection.folders.length === 0 ? "No Dreamcast game folders yet." : "Game folders:"
                                    color: Theme.textMuted; font.pixelSize: 13
                                }
                                Repeater {
                                    model: dreamcastSection.folders
                                    delegate: Item {
                                        id: dreamcastFolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 24

                                        Text {
                                            anchors {
                                                left: parent.left
                                                right: dreamcastFolderRemove.visible ? dreamcastFolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: "•  " + dreamcastFolderRow.modelData.path + "   ("
                                                  + (dreamcastFolderRow.modelData.own ? "added here" : dreamcastFolderRow.modelData.from)
                                                  + (dreamcastFolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: dreamcastFolderRow.modelData.missing ? Theme.dangerText
                                                 : dreamcastFolderRow.modelData.own ? Theme.textBody : Theme.textFaint
                                            font.pixelSize: 12
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        Rectangle {
                                            id: dreamcastFolderRemove
                                            visible: dreamcastFolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeDreamcastRomFolder(dreamcastFolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            width: 24; height: 24; radius: 6
                                            color: dreamcastFolderRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                            Text {
                                                anchors.centerIn: parent
                                                text: "✕"
                                                color: dreamcastFolderRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                font.pixelSize: 11
                                            }
                                            MouseArea {
                                                id: dreamcastFolderRemoveArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: dreamcastFolderRemove.padActivate()
                                            }
                                            ToolTip.visible: dreamcastFolderRemoveArea.containsMouse
                                            ToolTip.delay: 400
                                            ToolTip.text: "Stop looking in this folder"
                                        }
                                    }
                                }

                                Rectangle {
                                    readonly property bool padTarget: true
                                    function padActivate() { dreamcastFolderDialog.open() }
                                    width: 220; height: 36; radius: 18
                                    color: addDreamcastFolderArea.containsMouse ? Theme.accent : Theme.bgRaised
                                    border.color: addDreamcastFolderArea.containsMouse ? Theme.focusRing : Theme.borderControl
                                    Text {
                                        anchors.centerIn: parent
                                        text: "+ ADD DREAMCAST FOLDER…"
                                        font.pixelSize: 11; font.bold: true; font.letterSpacing: 1
                                        color: addDreamcastFolderArea.containsMouse ? Theme.textInverse : Theme.textSecondary
                                    }
                                    MouseArea {
                                        id: addDreamcastFolderArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: dreamcastFolderDialog.open()
                                    }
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
                                spacing: 6
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.cdiEmulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.cdiRomFolders : []

                                Text {
                                    visible: cdiSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No CD-i emulator set up yet. Scan the folder openCDi or RetroArch is in. RetroArch needs its SAME CDi or CDi 2015 core."
                                    color: Theme.textFaint; font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: cdiSection.emulators
                                    delegate: Rectangle {
                                        id: cdiRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56; radius: 8
                                        color: Theme.bgSurface
                                        border.color: Theme.borderQuiet; border.width: 1

                                        Column {
                                            anchors {
                                                left: parent.left; leftMargin: 14
                                                right: cdiButtons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: cdiRow.modelData.brand
                                                      + (cdiRow.modelData.version ? "  " + cdiRow.modelData.version : "")
                                                color: Theme.textBody; font.pixelSize: 14; font.bold: true
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (cdiRow.modelData.missing ? "Missing: " : "")
                                                      + (cdiRow.modelData.core ? cdiRow.modelData.core : cdiRow.modelData.exe)
                                                color: cdiRow.modelData.missing ? Theme.dangerText : Theme.textFaint
                                                font.pixelSize: 12
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: cdiButtons
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            Rectangle {
                                                id: cdiDefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultCdiEmulator(cdiRow.modelData.id)
                                                }
                                                readonly property bool isDefault: cdiRow.modelData.isDefault === true
                                                width: 120; height: 28; radius: 14
                                                color: cdiDefaultPill.isDefault ? Theme.accent
                                                     : (cdiDefaultArea.containsMouse ? Theme.bgEmphasis : "transparent")
                                                border.color: cdiDefaultPill.isDefault ? Theme.focusRing : Theme.borderControl
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: cdiDefaultPill.isDefault ? "DEFAULT" : "MAKE DEFAULT"
                                                    color: cdiDefaultPill.isDefault ? Theme.textInverse : Theme.textSecondary
                                                    font.pixelSize: 10; font.bold: true; font.letterSpacing: 1
                                                }
                                                MouseArea {
                                                    id: cdiDefaultArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: cdiDefaultPill.padActivate()
                                                }
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            Rectangle {
                                                id: cdiRemove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeCdiEmulator(cdiRow.modelData.id)
                                                }
                                                width: 28; height: 28; radius: 6
                                                color: cdiRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: "✕"
                                                    color: cdiRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                    font.pixelSize: 12
                                                }
                                                MouseArea {
                                                    id: cdiRemoveArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: cdiRemove.padActivate()
                                                }
                                                ToolTip.visible: cdiRemoveArea.containsMouse
                                                ToolTip.delay: 400
                                                ToolTip.text: "Remove from Vortex"
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: cdiSection.folders.length === 0 ? "No CD-i game folders yet." : "Game folders:"
                                    color: Theme.textMuted; font.pixelSize: 13
                                }
                                Repeater {
                                    model: cdiSection.folders
                                    delegate: Item {
                                        id: cdiFolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 24

                                        Text {
                                            anchors {
                                                left: parent.left
                                                right: cdiFolderRemove.visible ? cdiFolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: "•  " + cdiFolderRow.modelData.path + "   ("
                                                  + (cdiFolderRow.modelData.own ? "added here" : cdiFolderRow.modelData.from)
                                                  + (cdiFolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: cdiFolderRow.modelData.missing ? Theme.dangerText
                                                 : cdiFolderRow.modelData.own ? Theme.textBody : Theme.textFaint
                                            font.pixelSize: 12
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        Rectangle {
                                            id: cdiFolderRemove
                                            visible: cdiFolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeCdiRomFolder(cdiFolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            width: 24; height: 24; radius: 6
                                            color: cdiFolderRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                            Text {
                                                anchors.centerIn: parent
                                                text: "✕"
                                                color: cdiFolderRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                font.pixelSize: 11
                                            }
                                            MouseArea {
                                                id: cdiFolderRemoveArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: cdiFolderRemove.padActivate()
                                            }
                                            ToolTip.visible: cdiFolderRemoveArea.containsMouse
                                            ToolTip.delay: 400
                                            ToolTip.text: "Stop looking in this folder"
                                        }
                                    }
                                }

                                Rectangle {
                                    readonly property bool padTarget: true
                                    function padActivate() { cdiFolderDialog.open() }
                                    width: 220; height: 36; radius: 18
                                    color: addCdiFolderArea.containsMouse ? Theme.accent : Theme.bgRaised
                                    border.color: addCdiFolderArea.containsMouse ? Theme.focusRing : Theme.borderControl
                                    Text {
                                        anchors.centerIn: parent
                                        text: "+ ADD CD-I FOLDER…"
                                        font.pixelSize: 11; font.bold: true; font.letterSpacing: 1
                                        color: addCdiFolderArea.containsMouse ? Theme.textInverse : Theme.textSecondary
                                    }
                                    MouseArea {
                                        id: addCdiFolderArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: cdiFolderDialog.open()
                                    }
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
                                spacing: 6
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.gbEmulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.gbRomFolders : []

                                Text {
                                    visible: gbSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No Game Boy emulator set up yet. Scan the folder mGBA, SameBoy, Mesen or RetroArch is in. RetroArch needs its mGBA or SameBoy core."
                                    color: Theme.textFaint; font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: gbSection.emulators
                                    delegate: Rectangle {
                                        id: gbRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56; radius: 8
                                        color: Theme.bgSurface
                                        border.color: Theme.borderQuiet; border.width: 1

                                        Column {
                                            anchors {
                                                left: parent.left; leftMargin: 14
                                                right: gbButtons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: gbRow.modelData.brand
                                                      + (gbRow.modelData.version ? "  " + gbRow.modelData.version : "")
                                                color: Theme.textBody; font.pixelSize: 14; font.bold: true
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (gbRow.modelData.missing ? "Missing: " : "")
                                                      + (gbRow.modelData.core ? gbRow.modelData.core : gbRow.modelData.exe)
                                                color: gbRow.modelData.missing ? Theme.dangerText : Theme.textFaint
                                                font.pixelSize: 12
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: gbButtons
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            // One default for GB and GBC games, one for GBA
                                            // games; SameBoy has only the first.
                                            Repeater {
                                                model: gbRow.modelData.playsGba ? ["GB", "GBA"] : ["GB"]
                                                delegate: Rectangle {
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
                                                    width: 142; height: 28; radius: 14
                                                    color: gbDefaultPill.isDefault ? Theme.accent
                                                         : (gbDefaultArea.containsMouse ? Theme.bgEmphasis : "transparent")
                                                    border.color: gbDefaultPill.isDefault ? Theme.focusRing : Theme.borderControl
                                                    Text {
                                                        anchors.centerIn: parent
                                                        text: gbDefaultPill.modelData + (gbDefaultPill.isDefault ? " DEFAULT" : " MAKE DEFAULT")
                                                        color: gbDefaultPill.isDefault ? Theme.textInverse : Theme.textSecondary
                                                        font.pixelSize: 10; font.bold: true; font.letterSpacing: 1
                                                    }
                                                    MouseArea {
                                                        id: gbDefaultArea
                                                        anchors.fill: parent
                                                        hoverEnabled: true
                                                        cursorShape: Qt.PointingHandCursor
                                                        onClicked: gbDefaultPill.padActivate()
                                                    }
                                                    ToolTip.visible: gbDefaultArea.containsMouse
                                                    ToolTip.delay: 400
                                                    ToolTip.text: gbDefaultPill.modelData === "GBA"
                                                                  ? "The emulator Game Boy Advance games start in"
                                                                  : "The emulator Game Boy and Game Boy Color games start in"
                                                }
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            Rectangle {
                                                id: gbRemove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeGbEmulator(gbRow.modelData.id)
                                                }
                                                width: 28; height: 28; radius: 6
                                                color: gbRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: "✕"
                                                    color: gbRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                    font.pixelSize: 12
                                                }
                                                MouseArea {
                                                    id: gbRemoveArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: gbRemove.padActivate()
                                                }
                                                ToolTip.visible: gbRemoveArea.containsMouse
                                                ToolTip.delay: 400
                                                ToolTip.text: "Remove from Vortex"
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: gbSection.folders.length === 0 ? "No Game Boy or GBA game folders yet." : "Game folders:"
                                    color: Theme.textMuted; font.pixelSize: 13
                                }
                                Repeater {
                                    model: gbSection.folders
                                    delegate: Item {
                                        id: gbFolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 24

                                        Text {
                                            anchors {
                                                left: parent.left
                                                right: gbFolderRemove.visible ? gbFolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: "•  " + gbFolderRow.modelData.path + "   ("
                                                  + (gbFolderRow.modelData.own ? "added here" : gbFolderRow.modelData.from)
                                                  + (gbFolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: gbFolderRow.modelData.missing ? Theme.dangerText
                                                 : gbFolderRow.modelData.own ? Theme.textBody : Theme.textFaint
                                            font.pixelSize: 12
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        Rectangle {
                                            id: gbFolderRemove
                                            visible: gbFolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeGbRomFolder(gbFolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            width: 24; height: 24; radius: 6
                                            color: gbFolderRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                            Text {
                                                anchors.centerIn: parent
                                                text: "✕"
                                                color: gbFolderRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                font.pixelSize: 11
                                            }
                                            MouseArea {
                                                id: gbFolderRemoveArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: gbFolderRemove.padActivate()
                                            }
                                            ToolTip.visible: gbFolderRemoveArea.containsMouse
                                            ToolTip.delay: 400
                                            ToolTip.text: "Stop looking in this folder"
                                        }
                                    }
                                }

                                Rectangle {
                                    readonly property bool padTarget: true
                                    function padActivate() { gbFolderDialog.open() }
                                    width: 220; height: 36; radius: 18
                                    color: addGbFolderArea.containsMouse ? Theme.accent : Theme.bgRaised
                                    border.color: addGbFolderArea.containsMouse ? Theme.focusRing : Theme.borderControl
                                    Text {
                                        anchors.centerIn: parent
                                        text: "+ ADD GAME BOY FOLDER…"
                                        font.pixelSize: 11; font.bold: true; font.letterSpacing: 1
                                        color: addGbFolderArea.containsMouse ? Theme.textInverse : Theme.textSecondary
                                    }
                                    MouseArea {
                                        id: addGbFolderArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: gbFolderDialog.open()
                                    }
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
                                spacing: 6
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.ps1Emulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.ps1RomFolders : []

                                Text {
                                    visible: ps1Section.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No PS1 emulator set up yet. Scan the folder DuckStation or RetroArch is in. RetroArch needs its Beetle PSX HW, Beetle PSX, SwanStation or PCSX ReARMed core."
                                    color: Theme.textFaint; font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: ps1Section.emulators
                                    delegate: Rectangle {
                                        id: ps1Row
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56; radius: 8
                                        color: Theme.bgSurface
                                        border.color: Theme.borderQuiet; border.width: 1

                                        Column {
                                            anchors {
                                                left: parent.left; leftMargin: 14
                                                right: ps1Buttons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: ps1Row.modelData.brand
                                                      + (ps1Row.modelData.version ? "  " + ps1Row.modelData.version : "")
                                                color: Theme.textBody; font.pixelSize: 14; font.bold: true
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (ps1Row.modelData.missing ? "Missing: " : "")
                                                      + (ps1Row.modelData.core ? ps1Row.modelData.core : ps1Row.modelData.exe)
                                                color: ps1Row.modelData.missing ? Theme.dangerText : Theme.textFaint
                                                font.pixelSize: 12
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: ps1Buttons
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            Rectangle {
                                                id: ps1DefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultPs1Emulator(ps1Row.modelData.id)
                                                }
                                                readonly property bool isDefault: ps1Row.modelData.isDefault === true
                                                width: 120; height: 28; radius: 14
                                                color: ps1DefaultPill.isDefault ? Theme.accent
                                                     : (ps1DefaultArea.containsMouse ? Theme.bgEmphasis : "transparent")
                                                border.color: ps1DefaultPill.isDefault ? Theme.focusRing : Theme.borderControl
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: ps1DefaultPill.isDefault ? "DEFAULT" : "MAKE DEFAULT"
                                                    color: ps1DefaultPill.isDefault ? Theme.textInverse : Theme.textSecondary
                                                    font.pixelSize: 10; font.bold: true; font.letterSpacing: 1
                                                }
                                                MouseArea {
                                                    id: ps1DefaultArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: ps1DefaultPill.padActivate()
                                                }
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            Rectangle {
                                                id: ps1Remove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removePs1Emulator(ps1Row.modelData.id)
                                                }
                                                width: 28; height: 28; radius: 6
                                                color: ps1RemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: "✕"
                                                    color: ps1RemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                    font.pixelSize: 12
                                                }
                                                MouseArea {
                                                    id: ps1RemoveArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: ps1Remove.padActivate()
                                                }
                                                ToolTip.visible: ps1RemoveArea.containsMouse
                                                ToolTip.delay: 400
                                                ToolTip.text: "Remove from Vortex"
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: ps1Section.folders.length === 0 ? "No PS1 game folders yet." : "Game folders:"
                                    color: Theme.textMuted; font.pixelSize: 13
                                }
                                Repeater {
                                    model: ps1Section.folders
                                    delegate: Item {
                                        id: ps1FolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 24

                                        Text {
                                            anchors {
                                                left: parent.left
                                                right: ps1FolderRemove.visible ? ps1FolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: "•  " + ps1FolderRow.modelData.path + "   ("
                                                  + (ps1FolderRow.modelData.own ? "added here" : ps1FolderRow.modelData.from)
                                                  + (ps1FolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: ps1FolderRow.modelData.missing ? Theme.dangerText
                                                 : ps1FolderRow.modelData.own ? Theme.textBody : Theme.textFaint
                                            font.pixelSize: 12
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        Rectangle {
                                            id: ps1FolderRemove
                                            visible: ps1FolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removePs1RomFolder(ps1FolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            width: 24; height: 24; radius: 6
                                            color: ps1FolderRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                            Text {
                                                anchors.centerIn: parent
                                                text: "✕"
                                                color: ps1FolderRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                font.pixelSize: 11
                                            }
                                            MouseArea {
                                                id: ps1FolderRemoveArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: ps1FolderRemove.padActivate()
                                            }
                                            ToolTip.visible: ps1FolderRemoveArea.containsMouse
                                            ToolTip.delay: 400
                                            ToolTip.text: "Stop looking in this folder"
                                        }
                                    }
                                }

                                Rectangle {
                                    readonly property bool padTarget: true
                                    function padActivate() { ps1FolderDialog.open() }
                                    width: 190; height: 36; radius: 18
                                    color: addPs1FolderArea.containsMouse ? Theme.accent : Theme.bgRaised
                                    border.color: addPs1FolderArea.containsMouse ? Theme.focusRing : Theme.borderControl
                                    Text {
                                        anchors.centerIn: parent
                                        text: "+ ADD PS1 FOLDER…"
                                        font.pixelSize: 11; font.bold: true; font.letterSpacing: 1
                                        color: addPs1FolderArea.containsMouse ? Theme.textInverse : Theme.textSecondary
                                    }
                                    MouseArea {
                                        id: addPs1FolderArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: ps1FolderDialog.open()
                                    }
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
                                spacing: 6
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.pspEmulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.pspRomFolders : []

                                Text {
                                    visible: pspSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No PSP emulator set up yet. Scan the folder PPSSPP or RetroArch is in. RetroArch needs its PPSSPP core."
                                    color: Theme.textFaint; font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: pspSection.emulators
                                    delegate: Rectangle {
                                        id: pspRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56; radius: 8
                                        color: Theme.bgSurface
                                        border.color: Theme.borderQuiet; border.width: 1

                                        Column {
                                            anchors {
                                                left: parent.left; leftMargin: 14
                                                right: pspButtons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: pspRow.modelData.brand
                                                      + (pspRow.modelData.version ? "  " + pspRow.modelData.version : "")
                                                color: Theme.textBody; font.pixelSize: 14; font.bold: true
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (pspRow.modelData.missing ? "Missing: " : "")
                                                      + (pspRow.modelData.core ? pspRow.modelData.core : pspRow.modelData.exe)
                                                color: pspRow.modelData.missing ? Theme.dangerText : Theme.textFaint
                                                font.pixelSize: 12
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: pspButtons
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            Rectangle {
                                                id: pspDefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultPspEmulator(pspRow.modelData.id)
                                                }
                                                readonly property bool isDefault: pspRow.modelData.isDefault === true
                                                width: 120; height: 28; radius: 14
                                                color: pspDefaultPill.isDefault ? Theme.accent
                                                     : (pspDefaultArea.containsMouse ? Theme.bgEmphasis : "transparent")
                                                border.color: pspDefaultPill.isDefault ? Theme.focusRing : Theme.borderControl
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: pspDefaultPill.isDefault ? "DEFAULT" : "MAKE DEFAULT"
                                                    color: pspDefaultPill.isDefault ? Theme.textInverse : Theme.textSecondary
                                                    font.pixelSize: 10; font.bold: true; font.letterSpacing: 1
                                                }
                                                MouseArea {
                                                    id: pspDefaultArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: pspDefaultPill.padActivate()
                                                }
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            Rectangle {
                                                id: pspRemove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removePspEmulator(pspRow.modelData.id)
                                                }
                                                width: 28; height: 28; radius: 6
                                                color: pspRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: "✕"
                                                    color: pspRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                    font.pixelSize: 12
                                                }
                                                MouseArea {
                                                    id: pspRemoveArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: pspRemove.padActivate()
                                                }
                                                ToolTip.visible: pspRemoveArea.containsMouse
                                                ToolTip.delay: 400
                                                ToolTip.text: "Remove from Vortex"
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: pspSection.folders.length === 0 ? "No PSP game folders yet." : "Game folders:"
                                    color: Theme.textMuted; font.pixelSize: 13
                                }
                                Repeater {
                                    model: pspSection.folders
                                    delegate: Item {
                                        id: pspFolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 24

                                        Text {
                                            anchors {
                                                left: parent.left
                                                right: pspFolderRemove.visible ? pspFolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: "•  " + pspFolderRow.modelData.path + "   ("
                                                  + (pspFolderRow.modelData.own ? "added here" : pspFolderRow.modelData.from)
                                                  + (pspFolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: pspFolderRow.modelData.missing ? Theme.dangerText
                                                 : pspFolderRow.modelData.own ? Theme.textBody : Theme.textFaint
                                            font.pixelSize: 12
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        Rectangle {
                                            id: pspFolderRemove
                                            visible: pspFolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removePspRomFolder(pspFolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            width: 24; height: 24; radius: 6
                                            color: pspFolderRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                            Text {
                                                anchors.centerIn: parent
                                                text: "✕"
                                                color: pspFolderRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                font.pixelSize: 11
                                            }
                                            MouseArea {
                                                id: pspFolderRemoveArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: pspFolderRemove.padActivate()
                                            }
                                            ToolTip.visible: pspFolderRemoveArea.containsMouse
                                            ToolTip.delay: 400
                                            ToolTip.text: "Stop looking in this folder"
                                        }
                                    }
                                }

                                Rectangle {
                                    readonly property bool padTarget: true
                                    function padActivate() { pspFolderDialog.open() }
                                    width: 190; height: 36; radius: 18
                                    color: addPspFolderArea.containsMouse ? Theme.accent : Theme.bgRaised
                                    border.color: addPspFolderArea.containsMouse ? Theme.focusRing : Theme.borderControl
                                    Text {
                                        anchors.centerIn: parent
                                        text: "+ ADD PSP FOLDER…"
                                        font.pixelSize: 11; font.bold: true; font.letterSpacing: 1
                                        color: addPspFolderArea.containsMouse ? Theme.textInverse : Theme.textSecondary
                                    }
                                    MouseArea {
                                        id: addPspFolderArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: pspFolderDialog.open()
                                    }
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
                                spacing: 6
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.ps2Emulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.ps2RomFolders : []

                                Text {
                                    visible: ps2Section.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No PS2 emulator set up yet. Scan the folder PCSX2 or RetroArch is in. RetroArch needs its LRPS2 core."
                                    color: Theme.textFaint; font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: ps2Section.emulators
                                    delegate: Rectangle {
                                        id: ps2Row
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56; radius: 8
                                        color: Theme.bgSurface
                                        border.color: Theme.borderQuiet; border.width: 1

                                        Column {
                                            anchors {
                                                left: parent.left; leftMargin: 14
                                                right: ps2Buttons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: ps2Row.modelData.brand
                                                      + (ps2Row.modelData.version ? "  " + ps2Row.modelData.version : "")
                                                color: Theme.textBody; font.pixelSize: 14; font.bold: true
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (ps2Row.modelData.missing ? "Missing: " : "")
                                                      + (ps2Row.modelData.core ? ps2Row.modelData.core : ps2Row.modelData.exe)
                                                color: ps2Row.modelData.missing ? Theme.dangerText : Theme.textFaint
                                                font.pixelSize: 12
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: ps2Buttons
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            Rectangle {
                                                id: ps2DefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultPs2Emulator(ps2Row.modelData.id)
                                                }
                                                readonly property bool isDefault: ps2Row.modelData.isDefault === true
                                                width: 120; height: 28; radius: 14
                                                color: ps2DefaultPill.isDefault ? Theme.accent
                                                     : (ps2DefaultArea.containsMouse ? Theme.bgEmphasis : "transparent")
                                                border.color: ps2DefaultPill.isDefault ? Theme.focusRing : Theme.borderControl
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: ps2DefaultPill.isDefault ? "DEFAULT" : "MAKE DEFAULT"
                                                    color: ps2DefaultPill.isDefault ? Theme.textInverse : Theme.textSecondary
                                                    font.pixelSize: 10; font.bold: true; font.letterSpacing: 1
                                                }
                                                MouseArea {
                                                    id: ps2DefaultArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: ps2DefaultPill.padActivate()
                                                }
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            Rectangle {
                                                id: ps2Remove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removePs2Emulator(ps2Row.modelData.id)
                                                }
                                                width: 28; height: 28; radius: 6
                                                color: ps2RemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: "✕"
                                                    color: ps2RemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                    font.pixelSize: 12
                                                }
                                                MouseArea {
                                                    id: ps2RemoveArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: ps2Remove.padActivate()
                                                }
                                                ToolTip.visible: ps2RemoveArea.containsMouse
                                                ToolTip.delay: 400
                                                ToolTip.text: "Remove from Vortex"
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: ps2Section.folders.length === 0 ? "No PS2 game folders yet." : "Game folders:"
                                    color: Theme.textMuted; font.pixelSize: 13
                                }
                                Repeater {
                                    model: ps2Section.folders
                                    delegate: Item {
                                        id: ps2FolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 24

                                        Text {
                                            anchors {
                                                left: parent.left
                                                right: ps2FolderRemove.visible ? ps2FolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: "•  " + ps2FolderRow.modelData.path + "   ("
                                                  + (ps2FolderRow.modelData.own ? "added here" : ps2FolderRow.modelData.from)
                                                  + (ps2FolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: ps2FolderRow.modelData.missing ? Theme.dangerText
                                                 : ps2FolderRow.modelData.own ? Theme.textBody : Theme.textFaint
                                            font.pixelSize: 12
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        Rectangle {
                                            id: ps2FolderRemove
                                            visible: ps2FolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removePs2RomFolder(ps2FolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            width: 24; height: 24; radius: 6
                                            color: ps2FolderRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                            Text {
                                                anchors.centerIn: parent
                                                text: "✕"
                                                color: ps2FolderRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                font.pixelSize: 11
                                            }
                                            MouseArea {
                                                id: ps2FolderRemoveArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: ps2FolderRemove.padActivate()
                                            }
                                            ToolTip.visible: ps2FolderRemoveArea.containsMouse
                                            ToolTip.delay: 400
                                            ToolTip.text: "Stop looking in this folder"
                                        }
                                    }
                                }

                                Rectangle {
                                    readonly property bool padTarget: true
                                    function padActivate() { ps2FolderDialog.open() }
                                    width: 190; height: 36; radius: 18
                                    color: addPs2FolderArea.containsMouse ? Theme.accent : Theme.bgRaised
                                    border.color: addPs2FolderArea.containsMouse ? Theme.focusRing : Theme.borderControl
                                    Text {
                                        anchors.centerIn: parent
                                        text: "+ ADD PS2 FOLDER…"
                                        font.pixelSize: 11; font.bold: true; font.letterSpacing: 1
                                        color: addPs2FolderArea.containsMouse ? Theme.textInverse : Theme.textSecondary
                                    }
                                    MouseArea {
                                        id: addPs2FolderArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: ps2FolderDialog.open()
                                    }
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
                                spacing: 6
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.gcEmulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.gcRomFolders : []

                                Text {
                                    visible: gcSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "No GameCube emulator set up yet. Scan the folder Dolphin or RetroArch is in. RetroArch needs its Dolphin core."
                                    color: Theme.textFaint; font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: gcSection.emulators
                                    delegate: Rectangle {
                                        id: gcRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56; radius: 8
                                        color: Theme.bgSurface
                                        border.color: Theme.borderQuiet; border.width: 1

                                        Column {
                                            anchors {
                                                left: parent.left; leftMargin: 14
                                                right: gcButtons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: gcRow.modelData.brand
                                                      + (gcRow.modelData.version ? "  " + gcRow.modelData.version : "")
                                                color: Theme.textBody; font.pixelSize: 14; font.bold: true
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (gcRow.modelData.missing ? "Missing: "
                                                       : gcRow.modelData.coreFilesMissing
                                                         ? "Needs Dolphin's Sys folder in system\\dolphin-emu: " : "")
                                                      + (gcRow.modelData.core ? gcRow.modelData.core : gcRow.modelData.exe)
                                                color: gcRow.modelData.missing || gcRow.modelData.coreFilesMissing
                                                       ? Theme.dangerText : Theme.textFaint
                                                font.pixelSize: 12
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: gcButtons
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            Rectangle {
                                                id: gcDefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultGcEmulator(gcRow.modelData.id)
                                                }
                                                readonly property bool isDefault: gcRow.modelData.isDefault === true
                                                width: 120; height: 28; radius: 14
                                                color: gcDefaultPill.isDefault ? Theme.accent
                                                     : (gcDefaultArea.containsMouse ? Theme.bgEmphasis : "transparent")
                                                border.color: gcDefaultPill.isDefault ? Theme.focusRing : Theme.borderControl
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: gcDefaultPill.isDefault ? "DEFAULT" : "MAKE DEFAULT"
                                                    color: gcDefaultPill.isDefault ? Theme.textInverse : Theme.textSecondary
                                                    font.pixelSize: 10; font.bold: true; font.letterSpacing: 1
                                                }
                                                MouseArea {
                                                    id: gcDefaultArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: gcDefaultPill.padActivate()
                                                }
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            Rectangle {
                                                id: gcRemove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeGcEmulator(gcRow.modelData.id)
                                                }
                                                width: 28; height: 28; radius: 6
                                                color: gcRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: "✕"
                                                    color: gcRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                    font.pixelSize: 12
                                                }
                                                MouseArea {
                                                    id: gcRemoveArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: gcRemove.padActivate()
                                                }
                                                ToolTip.visible: gcRemoveArea.containsMouse
                                                ToolTip.delay: 400
                                                ToolTip.text: "Remove from Vortex"
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: gcSection.folders.length === 0 ? "No GameCube game folders yet." : "Game folders:"
                                    color: Theme.textMuted; font.pixelSize: 13
                                }
                                Repeater {
                                    model: gcSection.folders
                                    delegate: Item {
                                        id: gcFolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 24

                                        Text {
                                            anchors {
                                                left: parent.left
                                                right: gcFolderRemove.visible ? gcFolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: "•  " + gcFolderRow.modelData.path + "   ("
                                                  + (gcFolderRow.modelData.own ? "added here" : gcFolderRow.modelData.from)
                                                  + (gcFolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: gcFolderRow.modelData.missing ? Theme.dangerText
                                                 : gcFolderRow.modelData.own ? Theme.textBody : Theme.textFaint
                                            font.pixelSize: 12
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        Rectangle {
                                            id: gcFolderRemove
                                            visible: gcFolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeGcRomFolder(gcFolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            width: 24; height: 24; radius: 6
                                            color: gcFolderRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                            Text {
                                                anchors.centerIn: parent
                                                text: "✕"
                                                color: gcFolderRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                font.pixelSize: 11
                                            }
                                            MouseArea {
                                                id: gcFolderRemoveArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: gcFolderRemove.padActivate()
                                            }
                                            ToolTip.visible: gcFolderRemoveArea.containsMouse
                                            ToolTip.delay: 400
                                            ToolTip.text: "Stop looking in this folder"
                                        }
                                    }
                                }

                                Rectangle {
                                    readonly property bool padTarget: true
                                    function padActivate() { gcFolderDialog.open() }
                                    width: 190; height: 36; radius: 18
                                    color: addGcFolderArea.containsMouse ? Theme.accent : Theme.bgRaised
                                    border.color: addGcFolderArea.containsMouse ? Theme.focusRing : Theme.borderControl
                                    Text {
                                        anchors.centerIn: parent
                                        text: "+ ADD GAMECUBE FOLDER…"
                                        font.pixelSize: 11; font.bold: true; font.letterSpacing: 1
                                        color: addGcFolderArea.containsMouse ? Theme.textInverse : Theme.textSecondary
                                    }
                                    MouseArea {
                                        id: addGcFolderArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: gcFolderDialog.open()
                                    }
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
                                spacing: 6
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.wiiEmulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.wiiRomFolders : []

                                Text {
                                    visible: wiiSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "Dolphin is not set up yet. Scan the folder it is in, or add Dolphin.exe."
                                    color: Theme.textFaint; font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: wiiSection.emulators
                                    delegate: Rectangle {
                                        id: wiiRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56; radius: 8
                                        color: Theme.bgSurface
                                        border.color: Theme.borderQuiet; border.width: 1

                                        Column {
                                            anchors {
                                                left: parent.left; leftMargin: 14
                                                right: wiiButtons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: wiiRow.modelData.brand
                                                      + (wiiRow.modelData.version ? "  " + wiiRow.modelData.version : "")
                                                color: Theme.textBody; font.pixelSize: 14; font.bold: true
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (wiiRow.modelData.missing ? "Missing: " : "")
                                                      + wiiRow.modelData.exe
                                                color: wiiRow.modelData.missing ? Theme.dangerText : Theme.textFaint
                                                font.pixelSize: 12
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: wiiButtons
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            Rectangle {
                                                id: wiiDefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultWiiEmulator(wiiRow.modelData.id)
                                                }
                                                readonly property bool isDefault: wiiRow.modelData.isDefault === true
                                                width: 120; height: 28; radius: 14
                                                color: wiiDefaultPill.isDefault ? Theme.accent
                                                     : (wiiDefaultArea.containsMouse ? Theme.bgEmphasis : "transparent")
                                                border.color: wiiDefaultPill.isDefault ? Theme.focusRing : Theme.borderControl
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: wiiDefaultPill.isDefault ? "DEFAULT" : "MAKE DEFAULT"
                                                    color: wiiDefaultPill.isDefault ? Theme.textInverse : Theme.textSecondary
                                                    font.pixelSize: 10; font.bold: true; font.letterSpacing: 1
                                                }
                                                MouseArea {
                                                    id: wiiDefaultArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: wiiDefaultPill.padActivate()
                                                }
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            Rectangle {
                                                id: wiiRemove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeWiiEmulator(wiiRow.modelData.id)
                                                }
                                                width: 28; height: 28; radius: 6
                                                color: wiiRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: "✕"
                                                    color: wiiRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                    font.pixelSize: 12
                                                }
                                                MouseArea {
                                                    id: wiiRemoveArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: wiiRemove.padActivate()
                                                }
                                                ToolTip.visible: wiiRemoveArea.containsMouse
                                                ToolTip.delay: 400
                                                ToolTip.text: "Remove from Vortex"
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: wiiSection.folders.length === 0 ? "No Wii game folders yet." : "Game folders:"
                                    color: Theme.textMuted; font.pixelSize: 13
                                }
                                Repeater {
                                    model: wiiSection.folders
                                    delegate: Item {
                                        id: wiiFolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 24

                                        Text {
                                            anchors {
                                                left: parent.left
                                                right: wiiFolderRemove.visible ? wiiFolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: "•  " + wiiFolderRow.modelData.path + "   ("
                                                  + (wiiFolderRow.modelData.own ? "added here" : wiiFolderRow.modelData.from)
                                                  + (wiiFolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: wiiFolderRow.modelData.missing ? Theme.dangerText
                                                 : wiiFolderRow.modelData.own ? Theme.textBody : Theme.textFaint
                                            font.pixelSize: 12
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        Rectangle {
                                            id: wiiFolderRemove
                                            visible: wiiFolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeWiiRomFolder(wiiFolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            width: 24; height: 24; radius: 6
                                            color: wiiFolderRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                            Text {
                                                anchors.centerIn: parent
                                                text: "✕"
                                                color: wiiFolderRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                font.pixelSize: 11
                                            }
                                            MouseArea {
                                                id: wiiFolderRemoveArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: wiiFolderRemove.padActivate()
                                            }
                                            ToolTip.visible: wiiFolderRemoveArea.containsMouse
                                            ToolTip.delay: 400
                                            ToolTip.text: "Stop looking in this folder"
                                        }
                                    }
                                }

                                Rectangle {
                                    readonly property bool padTarget: true
                                    function padActivate() { wiiFolderDialog.open() }
                                    width: 190; height: 36; radius: 18
                                    color: addWiiFolderArea.containsMouse ? Theme.accent : Theme.bgRaised
                                    border.color: addWiiFolderArea.containsMouse ? Theme.focusRing : Theme.borderControl
                                    Text {
                                        anchors.centerIn: parent
                                        text: "+ ADD WII FOLDER…"
                                        font.pixelSize: 11; font.bold: true; font.letterSpacing: 1
                                        color: addWiiFolderArea.containsMouse ? Theme.textInverse : Theme.textSecondary
                                    }
                                    MouseArea {
                                        id: addWiiFolderArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: wiiFolderDialog.open()
                                    }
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
                                spacing: 6
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.wiiuEmulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.wiiuRomFolders : []

                                Text {
                                    visible: wiiuSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "Cemu is not set up yet. Scan the folder it is in, or add Cemu.exe."
                                    color: Theme.textFaint; font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: wiiuSection.emulators
                                    delegate: Rectangle {
                                        id: wiiuRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56; radius: 8
                                        color: Theme.bgSurface
                                        border.color: Theme.borderQuiet; border.width: 1

                                        Column {
                                            anchors {
                                                left: parent.left; leftMargin: 14
                                                right: wiiuButtons.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: wiiuRow.modelData.brand
                                                      + (wiiuRow.modelData.version ? "  " + wiiuRow.modelData.version : "")
                                                color: Theme.textBody; font.pixelSize: 14; font.bold: true
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (wiiuRow.modelData.missing ? "Missing: " : "")
                                                      + wiiuRow.modelData.exe
                                                color: wiiuRow.modelData.missing ? Theme.dangerText : Theme.textFaint
                                                font.pixelSize: 12
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        Row {
                                            id: wiiuButtons
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            spacing: 8

                                            Rectangle {
                                                id: wiiuDefaultPill
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.setDefaultWiiUEmulator(wiiuRow.modelData.id)
                                                }
                                                readonly property bool isDefault: wiiuRow.modelData.isDefault === true
                                                width: 120; height: 28; radius: 14
                                                color: wiiuDefaultPill.isDefault ? Theme.accent
                                                     : (wiiuDefaultArea.containsMouse ? Theme.bgEmphasis : "transparent")
                                                border.color: wiiuDefaultPill.isDefault ? Theme.focusRing : Theme.borderControl
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: wiiuDefaultPill.isDefault ? "DEFAULT" : "MAKE DEFAULT"
                                                    color: wiiuDefaultPill.isDefault ? Theme.textInverse : Theme.textSecondary
                                                    font.pixelSize: 10; font.bold: true; font.letterSpacing: 1
                                                }
                                                MouseArea {
                                                    id: wiiuDefaultArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: wiiuDefaultPill.padActivate()
                                                }
                                            }

                                            // Takes it out of Vortex only; nothing on disk is touched.
                                            Rectangle {
                                                id: wiiuRemove
                                                readonly property bool padTarget: true
                                                function padActivate() {
                                                    if (settingsRoot.api)
                                                        settingsRoot.api.removeWiiUEmulator(wiiuRow.modelData.id)
                                                }
                                                width: 28; height: 28; radius: 6
                                                color: wiiuRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: "✕"
                                                    color: wiiuRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                    font.pixelSize: 12
                                                }
                                                MouseArea {
                                                    id: wiiuRemoveArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: wiiuRemove.padActivate()
                                                }
                                                ToolTip.visible: wiiuRemoveArea.containsMouse
                                                ToolTip.delay: 400
                                                ToolTip.text: "Remove from Vortex"
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    wrapMode: Text.WordWrap
                                    text: wiiuSection.folders.length === 0 ? "No Wii U game folders yet." : "Game folders:"
                                    color: Theme.textMuted; font.pixelSize: 13
                                }
                                Repeater {
                                    model: wiiuSection.folders
                                    delegate: Item {
                                        id: wiiuFolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 24

                                        Text {
                                            anchors {
                                                left: parent.left
                                                right: wiiuFolderRemove.visible ? wiiuFolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: "•  " + wiiuFolderRow.modelData.path + "   ("
                                                  + (wiiuFolderRow.modelData.own ? "added here" : wiiuFolderRow.modelData.from)
                                                  + (wiiuFolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: wiiuFolderRow.modelData.missing ? Theme.dangerText
                                                 : wiiuFolderRow.modelData.own ? Theme.textBody : Theme.textFaint
                                            font.pixelSize: 12
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the rest follow the emulators.
                                        Rectangle {
                                            id: wiiuFolderRemove
                                            visible: wiiuFolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeWiiURomFolder(wiiuFolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            width: 24; height: 24; radius: 6
                                            color: wiiuFolderRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                            Text {
                                                anchors.centerIn: parent
                                                text: "✕"
                                                color: wiiuFolderRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                font.pixelSize: 11
                                            }
                                            MouseArea {
                                                id: wiiuFolderRemoveArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: wiiuFolderRemove.padActivate()
                                            }
                                            ToolTip.visible: wiiuFolderRemoveArea.containsMouse
                                            ToolTip.delay: 400
                                            ToolTip.text: "Stop looking in this folder"
                                        }
                                    }
                                }

                                Rectangle {
                                    readonly property bool padTarget: true
                                    function padActivate() { wiiuFolderDialog.open() }
                                    width: 190; height: 36; radius: 18
                                    color: addWiiUFolderArea.containsMouse ? Theme.accent : Theme.bgRaised
                                    border.color: addWiiUFolderArea.containsMouse ? Theme.focusRing : Theme.borderControl
                                    Text {
                                        anchors.centerIn: parent
                                        text: "+ ADD WII U FOLDER…"
                                        font.pixelSize: 11; font.bold: true; font.letterSpacing: 1
                                        color: addWiiUFolderArea.containsMouse ? Theme.textInverse : Theme.textSecondary
                                    }
                                    MouseArea {
                                        id: addWiiUFolderArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: wiiuFolderDialog.open()
                                    }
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
                                spacing: 6
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.xboxEmulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.xboxRomFolders : []

                                Text {
                                    visible: xboxSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "xemu is not set up yet. Scan the folder it is in, or add xemu.exe."
                                    color: Theme.textFaint; font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: xboxSection.emulators
                                    delegate: Rectangle {
                                        id: xboxRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56; radius: 8
                                        color: Theme.bgSurface
                                        border.color: Theme.borderQuiet; border.width: 1

                                        Column {
                                            anchors {
                                                left: parent.left; leftMargin: 14
                                                right: xboxRemove.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: xboxRow.modelData.brand
                                                      + (xboxRow.modelData.version ? "  " + xboxRow.modelData.version : "")
                                                color: Theme.textBody; font.pixelSize: 14; font.bold: true
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (xboxRow.modelData.missing ? "Missing: " : "") + xboxRow.modelData.exe
                                                color: xboxRow.modelData.missing ? Theme.dangerText : Theme.textFaint
                                                font.pixelSize: 12
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        // Takes it out of Vortex only; nothing on disk is touched.
                                        Rectangle {
                                            id: xboxRemove
                                            readonly property bool padTarget: true
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeXboxEmulator()
                                            }
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            width: 28; height: 28; radius: 6
                                            color: xboxRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                            Text {
                                                anchors.centerIn: parent
                                                text: "✕"
                                                color: xboxRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                font.pixelSize: 12
                                            }
                                            MouseArea {
                                                id: xboxRemoveArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: xboxRemove.padActivate()
                                            }
                                            ToolTip.visible: xboxRemoveArea.containsMouse
                                            ToolTip.delay: 400
                                            ToolTip.text: "Remove from Vortex"
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    text: xboxSection.folders.length === 0 ? "No Xbox game folders yet." : "Game folders:"
                                    color: Theme.textMuted; font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }
                                Repeater {
                                    model: xboxSection.folders
                                    delegate: Item {
                                        id: xboxFolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 24

                                        Text {
                                            anchors {
                                                left: parent.left
                                                right: xboxFolderRemove.visible ? xboxFolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: "•  " + xboxFolderRow.modelData.path + "   ("
                                                  + (xboxFolderRow.modelData.own ? "added here" : xboxFolderRow.modelData.from)
                                                  + (xboxFolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: xboxFolderRow.modelData.missing ? Theme.dangerText
                                                 : xboxFolderRow.modelData.own ? Theme.textBody : Theme.textFaint
                                            font.pixelSize: 12
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; xemu's own games folder follows xemu.
                                        Rectangle {
                                            id: xboxFolderRemove
                                            visible: xboxFolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeXboxRomFolder(xboxFolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            width: 24; height: 24; radius: 6
                                            color: xboxFolderRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                            Text {
                                                anchors.centerIn: parent
                                                text: "✕"
                                                color: xboxFolderRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                font.pixelSize: 11
                                            }
                                            MouseArea {
                                                id: xboxFolderRemoveArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: xboxFolderRemove.padActivate()
                                            }
                                            ToolTip.visible: xboxFolderRemoveArea.containsMouse
                                            ToolTip.delay: 400
                                            ToolTip.text: "Stop looking in this folder"
                                        }
                                    }
                                }

                                Rectangle {
                                    readonly property bool padTarget: true
                                    function padActivate() { xboxFolderDialog.open() }
                                    width: 190; height: 36; radius: 18
                                    color: addXboxFolderArea.containsMouse ? Theme.accent : Theme.bgRaised
                                    border.color: addXboxFolderArea.containsMouse ? Theme.focusRing : Theme.borderControl
                                    Text {
                                        anchors.centerIn: parent
                                        text: "+ ADD XBOX FOLDER…"
                                        font.pixelSize: 11; font.bold: true; font.letterSpacing: 1
                                        color: addXboxFolderArea.containsMouse ? Theme.textInverse : Theme.textSecondary
                                    }
                                    MouseArea {
                                        id: addXboxFolderArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: xboxFolderDialog.open()
                                    }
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
                                spacing: 6
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.xbox360Emulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.xbox360RomFolders : []

                                Text {
                                    visible: x360Section.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "Xenia is not set up yet. Scan the folder Xenia Manager or Xenia is in, or add its exe."
                                    color: Theme.textFaint; font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: x360Section.emulators
                                    delegate: Rectangle {
                                        id: x360Row
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: x360Row.modelData.manager ? 74 : 56; radius: 8
                                        color: Theme.bgSurface
                                        border.color: Theme.borderQuiet; border.width: 1

                                        Column {
                                            anchors {
                                                left: parent.left; leftMargin: 14
                                                right: x360Remove.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: x360Row.modelData.brand
                                                      + (x360Row.modelData.version ? "  " + x360Row.modelData.version : "")
                                                      + (x360Row.modelData.manager ? "  \u2014 via Xenia Manager" : "")
                                                color: Theme.textBody; font.pixelSize: 14; font.bold: true
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (x360Row.modelData.missing ? "Missing: " : "") + x360Row.modelData.exe
                                                color: x360Row.modelData.missing ? Theme.dangerText : Theme.textFaint
                                                font.pixelSize: 12
                                                elide: Text.ElideMiddle
                                            }
                                            Text {
                                                visible: !!x360Row.modelData.manager
                                                width: parent.width
                                                text: "Starts games through Xenia Manager, adding any it does not list yet."
                                                color: Theme.textFaint
                                                font.pixelSize: 12
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        // Takes it out of Vortex only; nothing on disk is touched.
                                        Rectangle {
                                            id: x360Remove
                                            readonly property bool padTarget: true
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeXbox360Emulator()
                                            }
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            width: 28; height: 28; radius: 6
                                            color: x360RemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                            Text {
                                                anchors.centerIn: parent
                                                text: "✕"
                                                color: x360RemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                font.pixelSize: 12
                                            }
                                            MouseArea {
                                                id: x360RemoveArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: x360Remove.padActivate()
                                            }
                                            ToolTip.visible: x360RemoveArea.containsMouse
                                            ToolTip.delay: 400
                                            ToolTip.text: "Remove from Vortex"
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    text: x360Section.folders.length === 0 ? "No Xbox 360 game folders yet." : "Game folders:"
                                    color: Theme.textMuted; font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }
                                Repeater {
                                    model: x360Section.folders
                                    delegate: Item {
                                        id: x360FolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 24

                                        Text {
                                            anchors {
                                                left: parent.left
                                                right: x360FolderRemove.visible ? x360FolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: "•  " + x360FolderRow.modelData.path + "   ("
                                                  + (x360FolderRow.modelData.own ? "added here" : x360FolderRow.modelData.from)
                                                  + (x360FolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: x360FolderRow.modelData.missing ? Theme.dangerText
                                                 : x360FolderRow.modelData.own ? Theme.textBody : Theme.textFaint
                                            font.pixelSize: 12
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the others follow Xenia Manager and Xenia.
                                        Rectangle {
                                            id: x360FolderRemove
                                            visible: x360FolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeXbox360RomFolder(x360FolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            width: 24; height: 24; radius: 6
                                            color: x360FolderRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                            Text {
                                                anchors.centerIn: parent
                                                text: "✕"
                                                color: x360FolderRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                font.pixelSize: 11
                                            }
                                            MouseArea {
                                                id: x360FolderRemoveArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: x360FolderRemove.padActivate()
                                            }
                                            ToolTip.visible: x360FolderRemoveArea.containsMouse
                                            ToolTip.delay: 400
                                            ToolTip.text: "Stop looking in this folder"
                                        }
                                    }
                                }

                                Rectangle {
                                    readonly property bool padTarget: true
                                    function padActivate() { x360FolderDialog.open() }
                                    width: 220; height: 36; radius: 18
                                    color: addX360FolderArea.containsMouse ? Theme.accent : Theme.bgRaised
                                    border.color: addX360FolderArea.containsMouse ? Theme.focusRing : Theme.borderControl
                                    Text {
                                        anchors.centerIn: parent
                                        text: "+ ADD XBOX 360 FOLDER…"
                                        font.pixelSize: 11; font.bold: true; font.letterSpacing: 1
                                        color: addX360FolderArea.containsMouse ? Theme.textInverse : Theme.textSecondary
                                    }
                                    MouseArea {
                                        id: addX360FolderArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: x360FolderDialog.open()
                                    }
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
                                spacing: 6
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.ps3Emulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.ps3RomFolders : []

                                Text {
                                    visible: ps3Section.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "RPCS3 is not set up yet. Scan the folder it is in, or add rpcs3.exe."
                                    color: Theme.textFaint; font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: ps3Section.emulators
                                    delegate: Rectangle {
                                        id: ps3Row
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56; radius: 8
                                        color: Theme.bgSurface
                                        border.color: Theme.borderQuiet; border.width: 1

                                        Column {
                                            anchors {
                                                left: parent.left; leftMargin: 14
                                                right: ps3Remove.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: ps3Row.modelData.brand
                                                      + (ps3Row.modelData.version ? "  " + ps3Row.modelData.version : "")
                                                color: Theme.textBody; font.pixelSize: 14; font.bold: true
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (ps3Row.modelData.missing ? "Missing: " : "") + ps3Row.modelData.exe
                                                color: ps3Row.modelData.missing ? Theme.dangerText : Theme.textFaint
                                                font.pixelSize: 12
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        // Takes it out of Vortex only; nothing on disk is touched.
                                        Rectangle {
                                            id: ps3Remove
                                            readonly property bool padTarget: true
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removePs3Emulator()
                                            }
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            width: 28; height: 28; radius: 6
                                            color: ps3RemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                            Text {
                                                anchors.centerIn: parent
                                                text: "✕"
                                                color: ps3RemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                font.pixelSize: 12
                                            }
                                            MouseArea {
                                                id: ps3RemoveArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: ps3Remove.padActivate()
                                            }
                                            ToolTip.visible: ps3RemoveArea.containsMouse
                                            ToolTip.delay: 400
                                            ToolTip.text: "Remove from Vortex"
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    text: ps3Section.folders.length === 0 ? "No PS3 game folders yet." : "Game folders:"
                                    color: Theme.textMuted; font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }
                                Repeater {
                                    model: ps3Section.folders
                                    delegate: Item {
                                        id: ps3FolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 24

                                        Text {
                                            anchors {
                                                left: parent.left
                                                right: ps3FolderRemove.visible ? ps3FolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: "•  " + ps3FolderRow.modelData.path + "   ("
                                                  + (ps3FolderRow.modelData.own ? "added here" : ps3FolderRow.modelData.from)
                                                  + (ps3FolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: ps3FolderRow.modelData.missing ? Theme.dangerText
                                                 : ps3FolderRow.modelData.own ? Theme.textBody : Theme.textFaint
                                            font.pixelSize: 12
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the other follows RPCS3.
                                        Rectangle {
                                            id: ps3FolderRemove
                                            visible: ps3FolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removePs3RomFolder(ps3FolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            width: 24; height: 24; radius: 6
                                            color: ps3FolderRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                            Text {
                                                anchors.centerIn: parent
                                                text: "✕"
                                                color: ps3FolderRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                font.pixelSize: 11
                                            }
                                            MouseArea {
                                                id: ps3FolderRemoveArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: ps3FolderRemove.padActivate()
                                            }
                                            ToolTip.visible: ps3FolderRemoveArea.containsMouse
                                            ToolTip.delay: 400
                                            ToolTip.text: "Stop looking in this folder"
                                        }
                                    }
                                }

                                Rectangle {
                                    readonly property bool padTarget: true
                                    function padActivate() { ps3FolderDialog.open() }
                                    width: 220; height: 36; radius: 18
                                    color: addPs3FolderArea.containsMouse ? Theme.accent : Theme.bgRaised
                                    border.color: addPs3FolderArea.containsMouse ? Theme.focusRing : Theme.borderControl
                                    Text {
                                        anchors.centerIn: parent
                                        text: "+ ADD PS3 FOLDER…"
                                        font.pixelSize: 11; font.bold: true; font.letterSpacing: 1
                                        color: addPs3FolderArea.containsMouse ? Theme.textInverse : Theme.textSecondary
                                    }
                                    MouseArea {
                                        id: addPs3FolderArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: ps3FolderDialog.open()
                                    }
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
                                spacing: 6
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.ps4Emulators : []
                                readonly property var folders: settingsRoot.api ? settingsRoot.api.ps4RomFolders : []

                                Text {
                                    visible: ps4Section.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "shadPS4 is not set up yet. Scan the folder it is in, or add shadPS4QtLauncher.exe or shadPS4.exe."
                                    color: Theme.textFaint; font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: ps4Section.emulators
                                    delegate: Rectangle {
                                        id: ps4Row
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56; radius: 8
                                        color: Theme.bgSurface
                                        border.color: Theme.borderQuiet; border.width: 1

                                        Column {
                                            anchors {
                                                left: parent.left; leftMargin: 14
                                                right: ps4Remove.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: ps4Row.modelData.brand
                                                      + (ps4Row.modelData.version ? "  " + ps4Row.modelData.version : "")
                                                color: Theme.textBody; font.pixelSize: 14; font.bold: true
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: ps4Row.modelData.missing ? "Missing: " + ps4Row.modelData.exe
                                                      : !ps4Row.modelData.ready ? "No shadPS4 version downloaded in " + ps4Row.modelData.exe
                                                      : (ps4Row.modelData.viaLauncher ? "The version selected in " : "") + ps4Row.modelData.exe
                                                color: ps4Row.modelData.missing || !ps4Row.modelData.ready ? Theme.dangerText : Theme.textFaint
                                                font.pixelSize: 12
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        // Takes it out of Vortex only; nothing on disk is touched.
                                        Rectangle {
                                            id: ps4Remove
                                            readonly property bool padTarget: true
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removePs4Emulator()
                                            }
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            width: 28; height: 28; radius: 6
                                            color: ps4RemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                            Text {
                                                anchors.centerIn: parent
                                                text: "✕"
                                                color: ps4RemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                font.pixelSize: 12
                                            }
                                            MouseArea {
                                                id: ps4RemoveArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: ps4Remove.padActivate()
                                            }
                                            ToolTip.visible: ps4RemoveArea.containsMouse
                                            ToolTip.delay: 400
                                            ToolTip.text: "Remove from Vortex"
                                        }
                                    }
                                }

                                Text {
                                    width: emulatorsColumn.width
                                    text: ps4Section.folders.length === 0 ? "No PS4 game folders yet." : "Game folders:"
                                    color: Theme.textMuted; font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }
                                Repeater {
                                    model: ps4Section.folders
                                    delegate: Item {
                                        id: ps4FolderRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 24

                                        Text {
                                            anchors {
                                                left: parent.left
                                                right: ps4FolderRemove.visible ? ps4FolderRemove.left : parent.right
                                                rightMargin: 8
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: "•  " + ps4FolderRow.modelData.path + "   ("
                                                  + (ps4FolderRow.modelData.own ? "added here" : ps4FolderRow.modelData.from)
                                                  + (ps4FolderRow.modelData.missing ? ", missing" : "") + ")"
                                            color: ps4FolderRow.modelData.missing ? Theme.dangerText
                                                 : ps4FolderRow.modelData.own ? Theme.textBody : Theme.textFaint
                                            font.pixelSize: 12
                                            elide: Text.ElideMiddle
                                        }

                                        // Only the folders added here can be taken
                                        // out; the others follow shadPS4.
                                        Rectangle {
                                            id: ps4FolderRemove
                                            visible: ps4FolderRow.modelData.own === true
                                            readonly property bool padTarget: visible
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removePs4RomFolder(ps4FolderRow.modelData.path)
                                            }
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            width: 24; height: 24; radius: 6
                                            color: ps4FolderRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                            Text {
                                                anchors.centerIn: parent
                                                text: "✕"
                                                color: ps4FolderRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                font.pixelSize: 11
                                            }
                                            MouseArea {
                                                id: ps4FolderRemoveArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: ps4FolderRemove.padActivate()
                                            }
                                            ToolTip.visible: ps4FolderRemoveArea.containsMouse
                                            ToolTip.delay: 400
                                            ToolTip.text: "Stop looking in this folder"
                                        }
                                    }
                                }

                                Rectangle {
                                    readonly property bool padTarget: true
                                    function padActivate() { ps4FolderDialog.open() }
                                    width: 220; height: 36; radius: 18
                                    color: addPs4FolderArea.containsMouse ? Theme.accent : Theme.bgRaised
                                    border.color: addPs4FolderArea.containsMouse ? Theme.focusRing : Theme.borderControl
                                    Text {
                                        anchors.centerIn: parent
                                        text: "+ ADD PS4 FOLDER…"
                                        font.pixelSize: 11; font.bold: true; font.letterSpacing: 1
                                        color: addPs4FolderArea.containsMouse ? Theme.textInverse : Theme.textSecondary
                                    }
                                    MouseArea {
                                        id: addPs4FolderArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: ps4FolderDialog.open()
                                    }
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
                                spacing: 6
                                readonly property var emulators: settingsRoot.api ? settingsRoot.api.vitaEmulators : []

                                Text {
                                    visible: vitaSection.emulators.length === 0
                                    width: emulatorsColumn.width
                                    text: "Vita3K is not set up yet. Scan the folder it is in, or add Vita3K.exe."
                                    color: Theme.textFaint; font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }

                                Repeater {
                                    model: vitaSection.emulators
                                    delegate: Rectangle {
                                        id: vitaRow
                                        required property var modelData
                                        width: emulatorsColumn.width
                                        height: 56; radius: 8
                                        color: Theme.bgSurface
                                        border.color: Theme.borderQuiet; border.width: 1

                                        Column {
                                            anchors {
                                                left: parent.left; leftMargin: 14
                                                right: vitaRemove.left; rightMargin: 14
                                                verticalCenter: parent.verticalCenter
                                            }
                                            spacing: 3
                                            Text {
                                                width: parent.width
                                                text: vitaRow.modelData.brand
                                                      + (vitaRow.modelData.version ? "  " + vitaRow.modelData.version : "")
                                                color: Theme.textBody; font.pixelSize: 14; font.bold: true
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                width: parent.width
                                                text: (vitaRow.modelData.missing ? "Missing: " : "") + vitaRow.modelData.exe
                                                color: vitaRow.modelData.missing ? Theme.dangerText : Theme.textFaint
                                                font.pixelSize: 12
                                                elide: Text.ElideMiddle
                                            }
                                        }

                                        // Takes it out of Vortex only; nothing on disk is touched.
                                        Rectangle {
                                            id: vitaRemove
                                            readonly property bool padTarget: true
                                            function padActivate() {
                                                if (settingsRoot.api)
                                                    settingsRoot.api.removeVitaEmulator()
                                            }
                                            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                                            width: 28; height: 28; radius: 6
                                            color: vitaRemoveArea.containsMouse ? Theme.dangerRest : "transparent"
                                            Text {
                                                anchors.centerIn: parent
                                                text: "✕"
                                                color: vitaRemoveArea.containsMouse ? Theme.textPrimary : Theme.textMuted
                                                font.pixelSize: 12
                                            }
                                            MouseArea {
                                                id: vitaRemoveArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: vitaRemove.padActivate()
                                            }
                                            ToolTip.visible: vitaRemoveArea.containsMouse
                                            ToolTip.delay: 400
                                            ToolTip.text: "Remove from Vortex"
                                        }
                                    }
                                }

                                Text {
                                    visible: vitaSection.emulators.length > 0
                                    width: emulatorsColumn.width
                                    text: "Games installed in Vita3K: "
                                          + (vitaSection.emulators.length > 0 ? vitaSection.emulators[0].storage : "")
                                    color: Theme.textMuted; font.pixelSize: 13
                                    wrapMode: Text.Wrap
                                }
                            }

                            // ── Shared by every platform ──
                            RowLayout {
                                Layout.fillWidth: true
                                Layout.topMargin: 6
                                spacing: 12

                                Rectangle {
                                    readonly property bool padTarget: true
                                    function padActivate() { emuFolderDialog.open() }
                                    implicitWidth: 170; implicitHeight: 42; radius: 21
                                    color: scanEmuArea.containsMouse ? Theme.accent : Theme.bgRaised
                                    border.color: scanEmuArea.containsMouse ? Theme.focusRing : Theme.borderControl
                                    Text {
                                        anchors.centerIn: parent
                                        text: "SCAN FOLDER…"
                                        font.pixelSize: 12; font.bold: true; font.letterSpacing: 1
                                        color: scanEmuArea.containsMouse ? Theme.textInverse : Theme.textSecondary
                                    }
                                    MouseArea {
                                        id: scanEmuArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: emuFolderDialog.open()
                                    }
                                }

                                Rectangle {
                                    readonly property bool padTarget: true
                                    function padActivate() { emuFileDialog.open() }
                                    implicitWidth: 170; implicitHeight: 42; radius: 21
                                    color: addEmuArea.containsMouse ? Theme.accent : Theme.bgRaised
                                    border.color: addEmuArea.containsMouse ? Theme.focusRing : Theme.borderControl
                                    Text {
                                        anchors.centerIn: parent
                                        text: "+ ADD EMULATOR"
                                        font.pixelSize: 12; font.bold: true; font.letterSpacing: 1
                                        color: addEmuArea.containsMouse ? Theme.textInverse : Theme.textSecondary
                                    }
                                    MouseArea {
                                        id: addEmuArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: emuFileDialog.open()
                                    }
                                }
                            }

                            // On its own line: why a game could not start may name a
                            // file and the folder it belongs in.
                            Text {
                                Layout.fillWidth: true
                                visible: settingsRoot.switchStatus !== ""
                                text: settingsRoot.switchStatus
                                color: Theme.textSecondary; font.pixelSize: 13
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

                    // ── PAGE: Removed games ──────────────────────────────────
                    //
                    // Games taken out of the library from a card's ⋮ menu. The
                    // scan honours that list, so this page is the only way
                    // back — which is the reason it exists at all.
                    ColumnLayout {
                        spacing: 18

                        Text {
                            Layout.fillWidth: true
                            text: "Games hidden from the library. Their files were never touched — "
                                  + "restoring one puts it back where it was."
                            color: Theme.textMuted; font.pixelSize: 14
                            wrapMode: Text.WordWrap
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            color: Theme.bgSunken; radius: 10
                            border.color: Theme.borderQuiet; border.width: 1
                            clip: true

                            Text {
                                anchors.centerIn: parent
                                width: parent.width - 60
                                visible: removedList.count === 0
                                // "three-dot" rather than a ⋮ glyph: no font
                                // family is set anywhere in this UI, and the
                                // one the panel falls back to draws it as a
                                // hairline that reads as a stray pipe.
                                text: "Nothing removed.\nUse the three-dot button on a game card to take one out of the library."
                                horizontalAlignment: Text.AlignHCenter
                                color: Theme.textFaint; font.pixelSize: 14
                                wrapMode: Text.WordWrap
                            }

                            ListView {
                                id: removedList
                                anchors.fill: parent
                                anchors.margins: 10
                                clip: true
                                spacing: 6

                                model: settingsRoot.api ? settingsRoot.api.removedGames : []

                                ScrollBar.vertical: VortexScrollBar { }

                                delegate: Rectangle {
                                    id: removedRow
                                    // An object rather than a path string: the
                                    // record carries the identity keys the
                                    // bridge matches on as well as the title.
                                    required property var modelData
                                    required property int index
                                    readonly property bool padFocused:
                                        settingsRoot.padShowing && settingsRoot.padLevel === "page"
                                        && settingsRoot.padRow === removedRow.index

                                    width: removedList.width - 20
                                    height: 46; radius: 8
                                    color: Theme.bgSurface

                                    // Hover tracking only — the row itself is
                                    // not clickable, exactly as above.
                                    MouseArea {
                                        id: removedRowHover
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        acceptedButtons: Qt.NoButton
                                    }

                                    Text {
                                        anchors {
                                            left: parent.left; leftMargin: 16
                                            right: parent.right; rightMargin: 190
                                            verticalCenter: parent.verticalCenter
                                        }
                                        text: removedRow.modelData.name
                                        color: Theme.textBody; font.pixelSize: 14
                                        elide: Text.ElideRight
                                    }

                                    Text {
                                        anchors {
                                            right: parent.right; rightMargin: 116
                                            verticalCenter: parent.verticalCenter
                                        }
                                        text: removedRow.modelData.source || ""
                                        color: Theme.textFaint; font.pixelSize: 11
                                        font.bold: true; font.letterSpacing: 1
                                    }

                                    // No confirm step: putting a game back
                                    // cannot lose anything.
                                    Rectangle {
                                        anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                                        width: 92; height: 28; radius: 14
                                        color: restoreArea.containsMouse ? Theme.accent : "transparent"
                                        border.color: restoreArea.containsMouse ? Theme.focusRing : Theme.borderControl
                                        border.width: 1
                                        opacity: removedRowHover.containsMouse || restoreArea.containsMouse
                                                 || removedRow.padFocused ? 1.0 : 0.55

                                        Text {
                                            anchors.centerIn: parent
                                            text: "RESTORE"
                                            color: restoreArea.containsMouse ? Theme.textInverse : Theme.textSecondary
                                            font.pixelSize: 10; font.bold: true; font.letterSpacing: 1
                                        }

                                        MouseArea {
                                            id: restoreArea
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: settingsRoot.restoreGame(removedRow.modelData)
                                        }
                                    }
                                }
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            text: settingsRoot.statusMessage
                            color: Theme.textMuted; font.pixelSize: 13
                            elide: Text.ElideRight
                        }
                    }

                    // ── PAGE: Recommendations ────────────────────────────────
                    // Taller than the popup at any window size, so the page
                    // scrolls rather than squeezing its sections. Same Flickable
                    // + VortexScrollBar pairing as the recommendations tab.
                    Flickable {
                        id: recsPage
                        onContentYChanged: settingsRoot.updateRing()

                        clip: true
                        contentWidth: width
                        contentHeight: recsColumn.height
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: VortexScrollBar { }

                        ColumnLayout {
                            id: recsColumn

                            // Leaves the scrollbar's 14px gutter free, so the
                            // wrapping description text never runs under it.
                            width: recsPage.width - 14
                            spacing: 18

                            Text {
                                Layout.fillWidth: true
                                text: "How Vortex ranks the picks on the Recommendations tab."
                                color: Theme.textMuted; font.pixelSize: 14
                                wrapMode: Text.WordWrap
                            }

                            Text {
                                text: "MOOD"
                                color: Theme.textFaint; font.pixelSize: 11; font.bold: true; font.letterSpacing: 2
                            }

                            // The same four moods as the startup picker, reachable
                            // again without restarting. Picking one re-ranks only —
                            // it does not rescan the disk, so it is cheap enough to
                            // change on a whim.
                            ComboBox {
                                id: moodPicker

                                // A opens the list; up/down walk it, A picks
                                // and B folds it away (padNavigate / padBack).
                                readonly property bool padTarget: true
                                function padActivate() { moodPicker.popup.open() }

                                HoverHandler { cursorShape: Qt.PointingHandCursor }

                                Layout.fillWidth: true
                                Layout.maximumWidth: 260
                                Layout.preferredHeight: 46

                                model: settingsRoot.moods
                                padding: 0
                                rightPadding: 36

                                // currentIndex is -1 until the first assignment lands.
                                readonly property var selected:
                                    settingsRoot.moods[Math.max(0, moodPicker.currentIndex)]

                                // api.currentMood is the source of truth, but choosing an
                                // item makes ComboBox write currentIndex itself, which
                                // would clobber a plain binding. A Binding element keeps
                                // reapplying, so a mood set anywhere else still shows here.
                                Binding {
                                    target: moodPicker
                                    property: "currentIndex"
                                    value: settingsRoot.moodIndex(
                                               settingsRoot.api ? settingsRoot.api.currentMood : 3)
                                }

                                onActivated: function (index) {
                                    if (settingsRoot.api)
                                        settingsRoot.api.setMood(settingsRoot.moods[index].id);
                                }

                                background: Rectangle {
                                    radius: 10
                                    color: moodPicker.hovered ? Theme.bgRaised : Theme.bgPanel
                                    border.width: 1
                                    border.color: moodPicker.popup.visible
                                                  ? moodPicker.selected.accent : Theme.borderMuted

                                    Behavior on color { ColorAnimation { duration: 150 } }
                                    Behavior on border.color { ColorAnimation { duration: 150 } }
                                }

                                contentItem: Item {
                                    Text {
                                        id: pickerIcon
                                        anchors { left: parent.left; leftMargin: 14; verticalCenter: parent.verticalCenter }
                                        text: moodPicker.selected.icon
                                        font.pixelSize: 18
                                    }

                                    Text {
                                        anchors {
                                            left: pickerIcon.right; leftMargin: 12
                                            right: parent.right
                                            verticalCenter: parent.verticalCenter
                                        }
                                        text: moodPicker.selected.name.toUpperCase()
                                        color: moodPicker.selected.accent
                                        font.pixelSize: 12; font.bold: true; font.letterSpacing: 1
                                        elide: Text.ElideRight
                                    }
                                }

                                indicator: Text {
                                    anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter }
                                    text: "▾"
                                    color: Theme.textMuted; font.pixelSize: 12
                                    rotation: moodPicker.popup.visible ? 180 : 0
                                    Behavior on rotation { NumberAnimation { duration: 150 } }
                                }

                                delegate: ItemDelegate {
                                    id: moodItem

                                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                                    required property int index
                                    required property var modelData

                                    readonly property bool current: moodPicker.currentIndex === moodItem.index

                                    width: moodItem.ListView.view ? moodItem.ListView.view.width : moodPicker.width
                                    height: 42
                                    padding: 0

                                    background: Rectangle {
                                        radius: 8
                                        color: moodItem.hovered
                                               || (moodPicker.highlightedIndex === moodItem.index && settingsRoot.padInControl)
                                               ? Theme.bgActive
                                               : (moodItem.current ? Theme.bgRaised : "transparent")
                                    }

                                    contentItem: Item {
                                        Text {
                                            id: itemIcon
                                            anchors { left: parent.left; leftMargin: 12; verticalCenter: parent.verticalCenter }
                                            text: moodItem.modelData.icon
                                            font.pixelSize: 16
                                        }

                                        Text {
                                            anchors {
                                                left: itemIcon.right; leftMargin: 12
                                                right: parent.right; rightMargin: 12
                                                verticalCenter: parent.verticalCenter
                                            }
                                            text: moodItem.modelData.name.toUpperCase()
                                            color: moodItem.current ? moodItem.modelData.accent : Theme.textBody
                                            font.pixelSize: 12; font.bold: true; font.letterSpacing: 1
                                            elide: Text.ElideRight
                                        }
                                    }
                                }

                                popup: Popup {
                                    y: moodPicker.height + 6
                                    width: moodPicker.width
                                    implicitHeight: contentItem.implicitHeight + 12
                                    padding: 6

                                    background: Rectangle {
                                        color: Theme.bgSurface; radius: 10
                                        border.color: Theme.borderMuted; border.width: 1
                                    }

                                    contentItem: ListView {
                                        clip: true
                                        implicitHeight: contentHeight
                                        spacing: 2
                                        model: moodPicker.delegateModel
                                        currentIndex: moodPicker.highlightedIndex
                                    }
                                }
                            }

                            Text {
                                Layout.topMargin: 8
                                text: "QUALITY FILTER"
                                color: Theme.textFaint; font.pixelSize: 11; font.bold: true; font.letterSpacing: 2
                            }

                            // Restricts the Discover picks to games that are widely
                            // played, highly rated or newly released. The library
                            // section is deliberately excluded: owned rows carry no
                            // rating counts at all, so "popular" cannot be answered
                            // for them, and the pool is only 18 games for 10 slots.
                            RowLayout {
                                Layout.fillWidth: true
                                Layout.maximumWidth: 420
                                spacing: 14

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 3

                                    Text {
                                        text: "Only well-known games"
                                        color: Theme.textBody; font.pixelSize: 14
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: "Limits discovery picks to games that are widely played, "
                                              + "highly rated, or newly released. Your own library is unaffected."
                                        color: Theme.textMuted; font.pixelSize: 12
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

                                    Layout.alignment: Qt.AlignTop
                                    padding: 0
                                    implicitWidth: 52
                                    implicitHeight: 30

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

                                    indicator: Rectangle {
                                        implicitWidth: 52
                                        implicitHeight: 30
                                        radius: height / 2
                                        color: curatedSwitch.checked ? Theme.switchOnBg : Theme.bgSurface
                                        border.width: 1
                                        border.color: curatedSwitch.checked
                                                      ? Theme.switchOn
                                                      : (curatedSwitch.hovered ? Theme.borderControl : Theme.borderMuted)

                                        Behavior on color { ColorAnimation { duration: 150 } }
                                        Behavior on border.color { ColorAnimation { duration: 150 } }

                                        Rectangle {
                                            width: 22; height: 22
                                            radius: height / 2
                                            anchors.verticalCenter: parent.verticalCenter
                                            x: curatedSwitch.checked ? parent.width - width - 4 : 4
                                            color: curatedSwitch.checked ? Theme.switchOn : Theme.bgSwitchHandle

                                            Behavior on x { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                                            Behavior on color { ColorAnimation { duration: 150 } }
                                        }
                                    }

                                    // The label lives in the RowLayout above, so the
                                    // control itself contributes no extra text.
                                    contentItem: Item {}
                                }
                            }

                            // The AI slop filter (analytics/ai_disclosure.py): Steam's AI
                            // disclosures, IGDB's ai-generated keywords and the user's own
                            // marks. Unlike the curated filter it covers every section and
                            // Browse too. On by default.
                            RowLayout {
                                Layout.fillWidth: true
                                Layout.maximumWidth: 420
                                spacing: 14

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 3

                                    Text {
                                        text: "Hide AI slop"
                                        color: Theme.textBody; font.pixelSize: 14
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: "Hides games whose art, voices or writing were AI-generated, "
                                              + "going by Steam's AI disclosure and IGDB. AI used only for code, "
                                              + "translation or the store page is fine. Applies to "
                                              + "Recommendations and Browse."
                                        color: Theme.textMuted; font.pixelSize: 12
                                        wrapMode: Text.WordWrap
                                    }
                                }

                                Switch {
                                    id: aiSlopSwitch
                                    readonly property bool padTarget: true
                                    readonly property Item padFrame: parent
                                    function padActivate() { settingsRoot.flipSwitch(aiSlopSwitch) }

                                    HoverHandler { cursorShape: Qt.PointingHandCursor }

                                    Layout.alignment: Qt.AlignTop
                                    padding: 0
                                    implicitWidth: 52
                                    implicitHeight: 30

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

                                    indicator: Rectangle {
                                        implicitWidth: 52
                                        implicitHeight: 30
                                        radius: height / 2
                                        color: aiSlopSwitch.checked ? Theme.switchOnBg : Theme.bgSurface
                                        border.width: 1
                                        border.color: aiSlopSwitch.checked
                                                      ? Theme.switchOn
                                                      : (aiSlopSwitch.hovered ? Theme.borderControl : Theme.borderMuted)

                                        Behavior on color { ColorAnimation { duration: 150 } }
                                        Behavior on border.color { ColorAnimation { duration: 150 } }

                                        Rectangle {
                                            width: 22; height: 22
                                            radius: height / 2
                                            anchors.verticalCenter: parent.verticalCenter
                                            x: aiSlopSwitch.checked ? parent.width - width - 4 : 4
                                            color: aiSlopSwitch.checked ? Theme.switchOn : Theme.bgSwitchHandle

                                            Behavior on x { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                                            Behavior on color { ColorAnimation { duration: 150 } }
                                        }
                                    }

                                    contentItem: Item {}
                                }
                            }

                            // The filter's list, in a window of its own: every game it
                            // hides, marked ones included, each with UNBLOCK, and the
                            // ones unblocked, each with BLOCK AGAIN.
                            RowLayout {
                                Layout.fillWidth: true
                                Layout.maximumWidth: 420
                                spacing: 14

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 3

                                    Text {
                                        text: "Blocked games"
                                        color: Theme.textBody; font.pixelSize: 14
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: "See every game the filter is hiding, and unblock any of them."
                                        color: Theme.textMuted; font.pixelSize: 12
                                        wrapMode: Text.WordWrap
                                    }
                                }

                                Rectangle {
                                    id: aiSlopListButton
                                    readonly property bool padTarget: true
                                    function padActivate() { aiSlopListWindow.openList() }

                                    Layout.alignment: Qt.AlignVCenter
                                    implicitWidth: 104; implicitHeight: 30; radius: 15
                                    color: aiSlopListHover.hovered ? Theme.accent : "transparent"
                                    border.color: aiSlopListHover.hovered ? Theme.focusRing : Theme.borderControl
                                    border.width: 1
                                    Behavior on color { ColorAnimation { duration: 150 } }

                                    Text {
                                        anchors.centerIn: parent
                                        text: "VIEW LIST"
                                        color: aiSlopListHover.hovered ? Theme.textInverse : Theme.textSecondary
                                        font.pixelSize: 10; font.bold: true; font.letterSpacing: 1
                                    }

                                    HoverHandler { id: aiSlopListHover; cursorShape: Qt.PointingHandCursor }
                                    TapHandler { onTapped: aiSlopListWindow.openList() }
                                }
                            }

                            Text {
                                Layout.topMargin: 8
                                text: "PLATFORMS"
                                color: Theme.textFaint; font.pixelSize: 11; font.bold: true; font.letterSpacing: 2
                            }

                            // The platform picker. Nothing ticked (the default) is PC
                            // only, exactly as recommendations always were. Ticked
                            // platforms get their own "ON YOUR PLATFORMS" row and,
                            // optionally, reserved Discover slots; the first tick
                            // downloads them in the background. One checkbox per
                            // console is a long list, so it folds away behind this
                            // header, the way the mood picker folds into its button.
                            Rectangle {
                                id: platformHeader

                                property bool expanded: false
                                readonly property var enabled_: settingsRoot.api
                                                                ? settingsRoot.api.enabledPlatforms : []

                                // A unfolds the checkboxes; B from inside them
                                // folds them back (padBack).
                                readonly property bool padTarget: true
                                function padActivate() { platformHeader.expanded = !platformHeader.expanded }

                                HoverHandler { id: platformHeaderHover; cursorShape: Qt.PointingHandCursor }
                                TapHandler { onTapped: platformHeader.expanded = !platformHeader.expanded }

                                Layout.fillWidth: true
                                Layout.maximumWidth: 560
                                Layout.preferredHeight: 62
                                radius: 10
                                color: platformHeaderHover.hovered ? Theme.bgRaised : Theme.bgPanel
                                border.width: 1
                                border.color: platformHeader.expanded ? Theme.borderControl : Theme.borderMuted

                                Behavior on color { ColorAnimation { duration: 150 } }
                                Behavior on border.color { ColorAnimation { duration: 150 } }

                                ColumnLayout {
                                    anchors {
                                        left: parent.left; leftMargin: 16
                                        right: platformChevron.left; rightMargin: 12
                                        verticalCenter: parent.verticalCenter
                                    }
                                    spacing: 3

                                    Text {
                                        text: "Platforms you play on"
                                        color: Theme.textBody; font.pixelSize: 14
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        readonly property int n: platformHeader.enabled_.length
                                        text: n === 0
                                              ? "PC only. Tick consoles to get picks for them too."
                                              : "PC + " + n + (n === 1 ? " platform" : " platforms")
                                                + (settingsRoot.api && settingsRoot.api.catalogRefreshing
                                                   ? " — downloading their games…" : "")
                                        color: n === 0 ? Theme.textMuted : Theme.switchOn
                                        font.pixelSize: 12
                                        elide: Text.ElideRight
                                    }
                                }

                                Text {
                                    id: platformChevron
                                    anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter }
                                    text: "▾"
                                    color: Theme.textMuted; font.pixelSize: 12
                                    rotation: platformHeader.expanded ? 180 : 0
                                    Behavior on rotation { NumberAnimation { duration: 150 } }
                                }
                            }

                            // The checkboxes, grouped as platforms.json groups them.
                            Rectangle {
                                id: platformBox

                                visible: platformHeader.expanded
                                Layout.fillWidth: true
                                Layout.maximumWidth: 560
                                Layout.topMargin: -8
                                implicitHeight: platformColumn.implicitHeight + 28
                                radius: 10
                                color: Theme.bgPanel
                                border.width: 1
                                border.color: Theme.borderMuted

                                Column {
                                    id: platformColumn

                                    anchors { left: parent.left; right: parent.right; top: parent.top; margins: 14 }
                                    spacing: 16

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
                                                font.pixelSize: 12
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
                                                text: platformGroup.modelData.title.toUpperCase()
                                                color: Theme.textFaint
                                                font.pixelSize: 10; font.bold: true; font.letterSpacing: 1.5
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
                                                        height: 32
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
                                                            width: 18; height: 18; radius: 4
                                                            color: platformCheck.checked ? Theme.positive : Theme.bgSurface
                                                            border.width: 1
                                                            border.color: platformCheck.checked ? Theme.positive : Theme.borderControl
                                                            Behavior on color { ColorAnimation { duration: 120 } }

                                                            Text {
                                                                anchors.centerIn: parent
                                                                visible: platformCheck.checked
                                                                text: "✓"
                                                                color: Theme.textInverse
                                                                font.pixelSize: 12; font.bold: true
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
                                                            font.pixelSize: 13
                                                            elide: Text.ElideRight
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            // Reserved Discover slots. The platforms' own row shows
                            // them either way; this decides whether they also get a
                            // few of Discover's twelve places. Inert until a
                            // platform is ticked -- there is nothing to reserve for.
                            RowLayout {
                                id: reserveRow

                                readonly property bool active: platformHeader.enabled_.length > 0

                                Layout.fillWidth: true
                                Layout.maximumWidth: 420
                                Layout.topMargin: 4
                                spacing: 14
                                enabled: reserveRow.active
                                opacity: reserveRow.active ? 1.0 : 0.45

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 3

                                    Text {
                                        text: "Reserve Discover slots for your platforms"
                                        color: Theme.textBody; font.pixelSize: 14
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: reserveRow.active
                                              ? "Hold some of Discover's 12 places for games on the platforms you ticked. "
                                                + "Off, they only appear in their own row."
                                              : "Tick a platform above to use this."
                                        color: Theme.textMuted; font.pixelSize: 12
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

                                                width: 28; height: 28; radius: 8
                                                color: stepHover.hovered && stepButton.usable ? Theme.bgRaised : Theme.bgSurface
                                                border.width: 1; border.color: Theme.borderMuted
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

                                    Layout.alignment: Qt.AlignTop
                                    padding: 0
                                    implicitWidth: 52
                                    implicitHeight: 30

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

                                    indicator: Rectangle {
                                        implicitWidth: 52
                                        implicitHeight: 30
                                        radius: height / 2
                                        color: reserveSwitch.checked ? Theme.switchOnBg : Theme.bgSurface
                                        border.width: 1
                                        border.color: reserveSwitch.checked
                                                      ? Theme.switchOn
                                                      : (reserveSwitch.hovered ? Theme.borderControl : Theme.borderMuted)

                                        Behavior on color { ColorAnimation { duration: 150 } }
                                        Behavior on border.color { ColorAnimation { duration: 150 } }

                                        Rectangle {
                                            width: 22; height: 22
                                            radius: height / 2
                                            anchors.verticalCenter: parent.verticalCenter
                                            x: reserveSwitch.checked ? parent.width - width - 4 : 4
                                            color: reserveSwitch.checked ? Theme.switchOn : Theme.bgSwitchHandle

                                            Behavior on x { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                                            Behavior on color { ColorAnimation { duration: 150 } }
                                        }
                                    }

                                    // The label lives in the RowLayout above, so the
                                    // control itself contributes no extra text.
                                    contentItem: Item {}
                                }
                            }

                            Text {
                                Layout.topMargin: 8
                                text: "PROFILE"
                                color: Theme.textFaint; font.pixelSize: 11; font.bold: true; font.letterSpacing: 2
                            }

                            // Drops the games you have actually played from the
                            // profile the moods rank with, leaving the mood itself
                            // and your hearted games. Neutral is deliberately
                            // exempt -- it has no mood weights to fall back on, so
                            // without a history it would rank on ratings alone.
                            // Played games stay out of the results either way.
                            RowLayout {
                                Layout.fillWidth: true
                                Layout.maximumWidth: 420
                                spacing: 14

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 3

                                    Text {
                                        text: "Ignore games you've played"
                                        color: Theme.textBody; font.pixelSize: 14
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: "Relaxed, Competitive and Immersive stop using your playtime, "
                                              + "and go on the mood and your favourites instead. Neutral is unaffected."
                                        color: Theme.textMuted; font.pixelSize: 12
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

                                    Layout.alignment: Qt.AlignTop
                                    padding: 0
                                    implicitWidth: 52
                                    implicitHeight: 30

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

                                    indicator: Rectangle {
                                        implicitWidth: 52
                                        implicitHeight: 30
                                        radius: height / 2
                                        color: ignorePlayedSwitch.checked ? Theme.switchOnBg : Theme.bgSurface
                                        border.width: 1
                                        border.color: ignorePlayedSwitch.checked
                                                      ? Theme.switchOn
                                                      : (ignorePlayedSwitch.hovered ? Theme.borderControl : Theme.borderMuted)

                                        Behavior on color { ColorAnimation { duration: 150 } }
                                        Behavior on border.color { ColorAnimation { duration: 150 } }

                                        Rectangle {
                                            width: 22; height: 22
                                            radius: height / 2
                                            anchors.verticalCenter: parent.verticalCenter
                                            x: ignorePlayedSwitch.checked ? parent.width - width - 4 : 4
                                            color: ignorePlayedSwitch.checked ? Theme.switchOn : Theme.bgSwitchHandle

                                            Behavior on x { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                                            Behavior on color { ColorAnimation { duration: 150 } }
                                        }
                                    }

                                    // The label lives in the RowLayout above, so the
                                    // control itself contributes no extra text.
                                    contentItem: Item {}
                                }
                            }

                            // The counterpart. A game that was played AND hearted
                            // counts as played, so it survives this one and only
                            // the pure hearts go -- the same call the cards make
                            // when they say "played" rather than "liked".
                            RowLayout {
                                Layout.fillWidth: true
                                Layout.maximumWidth: 420
                                spacing: 14

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 3

                                    Text {
                                        text: "Ignore games you've liked"
                                        color: Theme.textBody; font.pixelSize: 14
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: "Drops your favourites from the same three moods. "
                                              + "Turn both of these on and the picks come from the mood alone."
                                        color: Theme.textMuted; font.pixelSize: 12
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

                                    Layout.alignment: Qt.AlignTop
                                    padding: 0
                                    implicitWidth: 52
                                    implicitHeight: 30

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

                                    indicator: Rectangle {
                                        implicitWidth: 52
                                        implicitHeight: 30
                                        radius: height / 2
                                        color: ignoreLikedSwitch.checked ? Theme.switchOnBg : Theme.bgSurface
                                        border.width: 1
                                        border.color: ignoreLikedSwitch.checked
                                                      ? Theme.switchOn
                                                      : (ignoreLikedSwitch.hovered ? Theme.borderControl : Theme.borderMuted)

                                        Behavior on color { ColorAnimation { duration: 150 } }
                                        Behavior on border.color { ColorAnimation { duration: 150 } }

                                        Rectangle {
                                            width: 22; height: 22
                                            radius: height / 2
                                            anchors.verticalCenter: parent.verticalCenter
                                            x: ignoreLikedSwitch.checked ? parent.width - width - 4 : 4
                                            color: ignoreLikedSwitch.checked ? Theme.switchOn : Theme.bgSwitchHandle

                                            Behavior on x { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                                            Behavior on color { ColorAnimation { duration: 150 } }
                                        }
                                    }

                                    // The label lives in the RowLayout above, so the
                                    // control itself contributes no extra text.
                                    contentItem: Item {}
                                }
                            }

                            Text {
                                Layout.topMargin: 8
                                text: "PLAYTIME"
                                color: Theme.textFaint; font.pixelSize: 11; font.bold: true; font.letterSpacing: 2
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
                                Layout.maximumWidth: 420
                                spacing: 14

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 3

                                    Text {
                                        text: "Use Steam's own playtime"
                                        color: Theme.textBody; font.pixelSize: 14
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: "Steam games show the total Steam reports, exactly as it reports it. "
                                              + "It counts sessions you started outside Vortex, but none of it can be "
                                              + "broken down into time played and time idle. Leave this off and Vortex "
                                              + "tracks them itself, starting from the hours Steam already had."
                                        color: Theme.textMuted; font.pixelSize: 12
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

                                    Layout.alignment: Qt.AlignTop
                                    padding: 0
                                    implicitWidth: 52
                                    implicitHeight: 30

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

                                    indicator: Rectangle {
                                        implicitWidth: 52
                                        implicitHeight: 30
                                        radius: height / 2
                                        color: steamPlaytimeSwitch.checked ? Theme.switchOnBg : Theme.bgSurface
                                        border.width: 1
                                        border.color: steamPlaytimeSwitch.checked
                                                      ? Theme.switchOn
                                                      : (steamPlaytimeSwitch.hovered ? Theme.borderControl : Theme.borderMuted)

                                        Behavior on color { ColorAnimation { duration: 150 } }
                                        Behavior on border.color { ColorAnimation { duration: 150 } }

                                        Rectangle {
                                            width: 22; height: 22
                                            radius: height / 2
                                            anchors.verticalCenter: parent.verticalCenter
                                            x: steamPlaytimeSwitch.checked ? parent.width - width - 4 : 4
                                            color: steamPlaytimeSwitch.checked ? Theme.switchOn : Theme.bgSwitchHandle

                                            Behavior on x { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                                            Behavior on color { ColorAnimation { duration: 150 } }
                                        }
                                    }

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
                    ColumnLayout {
                        id: connectionsPage
                        spacing: 18

                        Text {
                            Layout.fillWidth: true
                            text: "Accounts Vortex can use to fill in your library."
                            color: Theme.textMuted; font.pixelSize: 14
                            wrapMode: Text.WordWrap
                        }

                        Text {
                            text: "STEAM ACCOUNT"
                            color: Theme.textFaint; font.pixelSize: 11; font.bold: true; font.letterSpacing: 2
                        }

                        // The session behind the Library's NOT INSTALLED
                        // toggle. Signing in happens on Steam's own page;
                        // Vortex keeps the session, never the password.
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.maximumWidth: 420
                            spacing: 14

                            readonly property bool signedIn:
                                !!settingsRoot.api && settingsRoot.api.steamSignedIn

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 3

                                Text {
                                    text: parent.parent.signedIn
                                          ? "Signed in as the account Steam is using"
                                          : "Not signed in for the account Steam is using"
                                    color: Theme.textBody; font.pixelSize: 14
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: "Lets the Library show the Steam games you own but haven't "
                                          + "installed (the NOT INSTALLED toggle). You sign in once per "
                                          + "Steam account, on Steam's own page, and Vortex follows "
                                          + "whichever account Steam is on. Signing out here forgets "
                                          + "only this account's session."
                                    color: Theme.textMuted; font.pixelSize: 12
                                    wrapMode: Text.WordWrap
                                }
                            }

                            Rectangle {
                                id: steamAccountButton
                                readonly property bool signedIn: parent.signedIn
                                readonly property bool padTarget: true
                                function padActivate() {
                                    steamAccountButton.signedIn ? settingsRoot.requestSteamSignOut()
                                                                : settingsRoot.requestSteamSignIn()
                                }
                                Layout.alignment: Qt.AlignTop
                                implicitWidth: 92; implicitHeight: 28; radius: 14
                                color: steamAccountArea.containsMouse ? Theme.accent : "transparent"
                                border.color: steamAccountArea.containsMouse ? Theme.focusRing : Theme.borderControl
                                border.width: 1

                                Text {
                                    anchors.centerIn: parent
                                    text: steamAccountButton.signedIn ? "SIGN OUT" : "SIGN IN"
                                    color: steamAccountArea.containsMouse ? Theme.textInverse : Theme.textSecondary
                                    font.pixelSize: 10; font.bold: true; font.letterSpacing: 1
                                }

                                MouseArea {
                                    id: steamAccountArea
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: steamAccountButton.signedIn ? settingsRoot.requestSteamSignOut()
                                                                           : settingsRoot.requestSteamSignIn()
                                }
                            }
                        }

                        Text {
                            Layout.topMargin: 10
                            text: "EPIC GAMES ACCOUNT"
                            color: Theme.textFaint; font.pixelSize: 11; font.bold: true; font.letterSpacing: 2
                        }

                        // The session Legendary installs, updates and lists
                        // Epic games with. Signing in happens on Epic's own
                        // page; Vortex keeps the session, never the password.
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.maximumWidth: 420
                            spacing: 14

                            readonly property bool signedIn:
                                !!settingsRoot.api && settingsRoot.api.epicSignedIn
                            readonly property bool available:
                                !!settingsRoot.api && settingsRoot.api.legendaryAvailable

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 3

                                Text {
                                    text: !parent.parent.available ? "Unavailable in this build"
                                          : parent.parent.signedIn
                                            ? ("Signed in to Epic Games"
                                               + (settingsRoot.api.epicAccount
                                                  ? " as " + settingsRoot.api.epicAccount : ""))
                                            : "Not signed in"
                                    color: Theme.textBody; font.pixelSize: 14
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: parent.parent.available
                                          ? "Shows the Epic games you own (the NOT INSTALLED toggle) and "
                                            + "lets Vortex install, pause, update and uninstall them through "
                                            + "Legendary, an open-source Epic client. You sign in once, on "
                                            + "Epic's own page. Games the Epic Games Launcher installed are "
                                            + "listed and launched either way."
                                          : "Legendary isn't included in this build, so Epic games installed "
                                            + "by the Epic Games Launcher are listed and launched through it, "
                                            + "but sign-in and installs from Vortex are off."
                                    color: Theme.textMuted; font.pixelSize: 12
                                    wrapMode: Text.WordWrap
                                }
                            }

                            Rectangle {
                                id: epicAccountButton
                                readonly property bool signedIn: parent.signedIn
                                readonly property bool padTarget: true
                                function padActivate() {
                                    epicAccountButton.signedIn ? settingsRoot.requestEpicSignOut()
                                                               : settingsRoot.requestEpicSignIn()
                                }
                                visible: parent.available
                                Layout.alignment: Qt.AlignTop
                                implicitWidth: 92; implicitHeight: 28; radius: 14
                                color: epicAccountArea.containsMouse ? Theme.accent : "transparent"
                                border.color: epicAccountArea.containsMouse ? Theme.focusRing : Theme.borderControl
                                border.width: 1

                                Text {
                                    anchors.centerIn: parent
                                    text: epicAccountButton.signedIn ? "SIGN OUT" : "SIGN IN"
                                    color: epicAccountArea.containsMouse ? Theme.textInverse : Theme.textSecondary
                                    font.pixelSize: 10; font.bold: true; font.letterSpacing: 1
                                }

                                MouseArea {
                                    id: epicAccountArea
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: epicAccountButton.signedIn ? settingsRoot.requestEpicSignOut()
                                                                          : settingsRoot.requestEpicSignIn()
                                }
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
