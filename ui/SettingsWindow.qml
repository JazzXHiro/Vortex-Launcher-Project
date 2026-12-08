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
    readonly property bool padMenuOpen: moodPicker.popup.visible
    readonly property bool padArmed: settingsRoot.armedIndex >= 0

    readonly property bool padOnList:
        settingsRoot.activeSection === "Directories" || settingsRoot.activeSection === "Removed games"

    function padReset() {
        settingsRoot.padLevel = "sidebar"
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

    // Keeps the selection inside the scrolling Recommendations page.
    function revealTarget(item) {
        if (!item || settingsRoot.pageRoot() !== recsPage)
            return
        const f = settingsRoot.frameOf(item)
        const top = f.mapToItem(recsColumn, 0, 0).y
        const limit = Math.max(0, recsPage.contentHeight - recsPage.height)
        if (top - 12 < recsPage.contentY)
            recsPage.contentY = Math.max(0, top - 12)
        else if (top + f.height + 12 > recsPage.contentY + recsPage.height)
            recsPage.contentY = Math.min(limit, top + f.height + 12 - recsPage.height)
    }

    function padFocus(item) {
        settingsRoot.padItem = item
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

    // ── Entry points from main.qml ──────────────────────────────────────────
    function padEnterPage() {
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
            settingsRoot.armedIndex = -1
            settingsRoot.activeSection = settingsRoot.sections[next]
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
            settingsRoot.padLevel = "sidebar"
    }

    function padAccept() {
        if (settingsRoot.padLevel === "sidebar") {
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
        if (moodPicker.popup.visible) {
            moodPicker.popup.close()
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
        settingsRoot.padLevel = "sidebar"
        return true
    }

    function isInside(item, ancestor) {
        for (let p = item; p; p = p.parent)
            if (p === ancestor) return true
        return false
    }

    // X: on Directories, the ADD DIRECTORY shortcut.
    function padX() {
        if (settingsRoot.activeSection === "Directories")
            settingsRoot.requestAddDirectory()
    }

    // Right stick: left/right move the selected slider (or the page's only
    // one), up/down scroll the Recommendations page.
    function padAdjust(direction) {
        if (direction === "left" || direction === "right") {
            const slider = settingsRoot.padItem && settingsRoot.padItem.padSlider
                           ? settingsRoot.padItem
                           : (settingsRoot.activeSection === "UI" ? cardSizeSlider : null)
            if (slider === cardSizeSlider)
                settingsRoot.slideCardSize(direction === "right" ? 0.01 : -0.01)
            return
        }
        if (settingsRoot.pageRoot() === recsPage) {
            const limit = Math.max(0, recsPage.contentHeight - recsPage.height)
            recsPage.contentY = Math.max(0, Math.min(limit, recsPage.contentY + (direction === "down" ? 60 : -60)))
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
    onClosed: settingsRoot.commitSlide()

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

        function onSwitchEmulatorMissing(name) {
            settingsRoot.activeSection = "Emulators";
            settingsRoot.switchStatus = "Set up a Switch emulator to play " + name + ".";
            settingsRoot.keepSwitchStatus = true;
            settingsRoot.open();
            settingsRoot.padReset();
        }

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
                                onClicked: {
                                    // A row armed on the Directories page must not
                                    // still be armed when the user returns to it.
                                    settingsRoot.armedIndex = -1;
                                    settingsRoot.activeSection = sectionButton.modelData;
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

                Text {
                    Layout.fillWidth: true
                    Layout.rightMargin: 40
                    text: settingsRoot.activeSection
                    color: Theme.textPrimary; font.pixelSize: 24; font.bold: true
                    opacity: settingsRoot.ghosted ? 0 : 1
                    Behavior on opacity { NumberAnimation { duration: 150 } }
                }

                // One page per entry in `sections`, in the same order.
                StackLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    currentIndex: settingsRoot.sections.indexOf(settingsRoot.activeSection)

                    // ── PAGE: General ────────────────────────────────────────
                    ColumnLayout {
                        id: generalPage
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

                        // Holds the rows at the top of the page.
                        Item { Layout.fillHeight: true }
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

                        // The Upcoming rail's interest floor. On by default:
                        // without it the rail fills with tomorrow's placeholders.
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
                                    text: "Only hyped upcoming games"
                                    color: Theme.textBody; font.pixelSize: 14
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: "Hides unreleased games few people on IGDB are "
                                          + "following, which are mostly placeholder listings."
                                    color: Theme.textMuted; font.pixelSize: 12
                                    wrapMode: Text.WordWrap
                                }
                            }

                            Switch {
                                id: upcomingHypedSwitch
                                // A pad stop; the ring goes round the whole row.
                                readonly property bool padTarget: true
                                readonly property Item padFrame: parent
                                function padActivate() { settingsRoot.flipSwitch(upcomingHypedSwitch) }

                                HoverHandler { cursorShape: Qt.PointingHandCursor }

                                Layout.alignment: Qt.AlignTop
                                padding: 0
                                implicitWidth: 52
                                implicitHeight: 30

                                Binding {
                                    target: upcomingHypedSwitch
                                    property: "checked"
                                    value: settingsRoot.api ? settingsRoot.api.upcomingHypedOnly : true
                                }

                                onToggled: {
                                    if (settingsRoot.api)
                                        settingsRoot.api.setUpcomingHypedOnly(upcomingHypedSwitch.checked);
                                }

                                indicator: Rectangle {
                                    implicitWidth: 52
                                    implicitHeight: 30
                                    radius: height / 2
                                    color: upcomingHypedSwitch.checked ? Theme.switchOnBg : Theme.bgSurface
                                    border.width: 1
                                    border.color: upcomingHypedSwitch.checked
                                                  ? Theme.switchOn
                                                  : (upcomingHypedSwitch.hovered ? Theme.borderControl : Theme.borderMuted)

                                    Behavior on color { ColorAnimation { duration: 150 } }
                                    Behavior on border.color { ColorAnimation { duration: 150 } }

                                    Rectangle {
                                        width: 22; height: 22
                                        radius: height / 2
                                        anchors.verticalCenter: parent.verticalCenter
                                        x: upcomingHypedSwitch.checked ? parent.width - width - 4 : 4
                                        color: upcomingHypedSwitch.checked ? Theme.switchOn : Theme.bgSwitchHandle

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
                    // The Switch emulators PLAY starts games in. The games
                    // themselves come from the folders the emulators list in
                    // their own settings, shown below the list.
                    ColumnLayout {
                        id: emulatorsPage
                        spacing: 14

                        Text {
                            Layout.fillWidth: true
                            text: "Switch emulators Vortex starts games in. Your games come from the "
                                  + "folders the emulators themselves scan: add a folder in Eden or "
                                  + "Ryujinx and its games show up in the library."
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
                                visible: emuList.count === 0
                                text: settingsRoot.api && settingsRoot.api.switchScanning
                                      ? "Looking for emulators…"
                                      : "No emulators set up yet.\nScan the folder you keep them in, or add one by hand."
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
                            Layout.fillWidth: true
                            spacing: 4
                            readonly property var folders: settingsRoot.api ? settingsRoot.api.switchRomFolders : []

                            Text {
                                text: parent.folders.length === 0
                                      ? "No game folders found in any emulator's settings yet."
                                      : "Game folders, from the emulators' own settings:"
                                color: Theme.textMuted; font.pixelSize: 13
                            }
                            Repeater {
                                model: parent.folders
                                delegate: Text {
                                    required property var modelData
                                    width: emulatorsPage.width
                                    text: "•  " + modelData.path + "   (" + modelData.from
                                          + (modelData.missing ? ", missing" : "") + ")"
                                    color: modelData.missing ? Theme.dangerText : Theme.textFaint
                                    font.pixelSize: 12
                                    elide: Text.ElideMiddle
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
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

                            Text {
                                Layout.fillWidth: true
                                text: settingsRoot.switchStatus
                                color: Theme.textMuted; font.pixelSize: 13
                                wrapMode: Text.WordWrap
                                maximumLineCount: 2
                                elide: Text.ElideRight
                            }
                        }

                        FolderDialog {
                            id: emuFolderDialog
                            title: "Folder your Switch emulators are in"
                            onAccepted: {
                                if (!settingsRoot.api) return
                                settingsRoot.switchStatus = "Looking for emulators…"
                                settingsRoot.api.scanSwitchEmulators(String(emuFolderDialog.selectedFolder))
                            }
                        }

                        FileDialog {
                            id: emuFileDialog
                            title: "Choose a Switch emulator"
                            nameFilters: ["Emulators (*.exe)"]
                            onAccepted: {
                                if (!settingsRoot.api) return
                                const why = settingsRoot.api.addSwitchEmulator(String(emuFileDialog.selectedFile))
                                settingsRoot.switchStatus = why !== "" ? why : "Added — rescanning library…"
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
                                text: "CATALOG"
                                color: Theme.textFaint; font.pixelSize: 11; font.bold: true; font.letterSpacing: 2
                            }

                            // The games Discover picks from: every platform, plus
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
                                        text: "Game catalog"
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
