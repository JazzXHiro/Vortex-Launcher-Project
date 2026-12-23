pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Vortex

// The AI slop filter's list, opened from Settings → Recommendations. Built
// like the settings panel it opens over -- the same frame, a section column
// on the left, the page on the right -- with two sections: the games the
// filter is hiding now, each with UNBLOCK, and the ones the user unblocked,
// each with BLOCK AGAIN.
//
// The bridge reads the list fresh on every open (ai_disclosure.py --list).
// Each section is a local copy of the bridge's list, so a game taken off it
// slides out while the rest close up, rather than the list being rebuilt and
// thrown back to the top.
Popup {
    id: slopWindow

    property var api: vortexApi
    readonly property var sections: ["Blocked", "Unblocked"]
    property string activeSection: "Blocked"

    // ── Controller ──────────────────────────────────────────────────────────
    // SettingsWindow hands the pad's input here while this is up: up/down walk
    // the rows, left/right switch section, A is the row's button, B closes.
    property var pad: controller
    readonly property bool padShowing:
        (slopWindow.pad ? slopWindow.pad.padInControl : false) && slopWindow.visible
    property int padRow: 0

    readonly property ListView activeList:
        slopWindow.activeSection === "Blocked" ? blockedView : unblockedView

    function openList() {
        slopWindow.activeSection = "Blocked"
        slopWindow.padRow = 0
        searchBox.clear()
        slopWindow.open()
        if (slopWindow.api)
            slopWindow.api.loadAiSlopBlocked()
    }

    function matches(name) {
        const query = searchBox.text.trim().toLowerCase()
        return query.length === 0 || String(name || "").toLowerCase().indexOf(query) >= 0
    }

    // The rows the search leaves, as indexes into the active section.
    function shownRows() {
        const model = slopWindow.activeList.model
        const out = []
        for (let i = 0; i < model.count; ++i)
            if (slopWindow.matches(model.get(i).modelData.name))
                out.push(i)
        return out
    }

    function padNavigate(direction) {
        if (direction === "left" || direction === "right") {
            slopWindow.activeSection = direction === "left" ? "Blocked" : "Unblocked"
            return
        }
        const rows = slopWindow.shownRows()
        if (rows.length === 0)
            return
        let at = rows.indexOf(slopWindow.padRow)
        if (at < 0)
            at = 0
        else
            at = Math.max(0, Math.min(rows.length - 1, at + (direction === "down" ? 1 : -1)))
        slopWindow.padRow = rows[at]
        slopWindow.activeList.positionViewAtIndex(slopWindow.padRow, ListView.Contain)
    }

    function padAccept() {
        const rows = slopWindow.shownRows()
        if (rows.indexOf(slopWindow.padRow) < 0)
            return
        slopWindow.act(slopWindow.activeList.model.get(slopWindow.padRow).modelData)
    }

    // True: B is always used here, closing the search box's caret first.
    function padBack() {
        if (searchBox.editing)
            searchBox.release()
        else
            slopWindow.close()
        return true
    }

    function padFocusSearch() {
        searchBox.focusField()
    }

    // UNBLOCK or BLOCK AGAIN, by section. The pad stays on the same row
    // number, which is now the game below the one that left.
    function act(entry) {
        if (!slopWindow.api)
            return
        // A plain copy: the row holds the list model's reference to it.
        const game = {
            steamAppId: entry.steamAppId || 0, igdbId: entry.igdbId || 0,
            name: entry.name || "", why: entry.why || "",
            marked: entry.marked === true, flagged: entry.flagged === true
        }
        if (slopWindow.activeSection === "Blocked")
            slopWindow.api.unblockAiSlop(game)
        else
            slopWindow.api.reblockAiSlop(game)
    }

    onActiveSectionChanged: slopWindow.padRow = 0

    // ── The two sections' local lists ───────────────────────────────────────
    // A new list that is the old one with entries taken out removes just
    // those (animated); anything else is a fresh list. One role, modelData.
    function cardKey(game) {
        return (game.steamAppId || 0) + ":" + (game.igdbId || 0) + ":" + (game.name || "")
    }
    function sync(model, games, holder) {
        const next = games || []
        const nextKeys = next.map(slopWindow.cardKey)
        const oldKeys = holder.keys
        let removal = nextKeys.length < oldKeys.length
        if (removal) {
            let at = 0
            for (let i = 0; i < oldKeys.length && at < nextKeys.length; i++)
                if (oldKeys[i] === nextKeys[at]) at++
            removal = at === nextKeys.length
        }
        if (removal) {
            const keep = {}
            nextKeys.forEach(function (key) { keep[key] = true })
            for (let i = oldKeys.length - 1; i >= 0; i--)
                if (!keep[oldKeys[i]])
                    model.remove(i)
        } else {
            model.clear()
            for (let i = 0; i < next.length; i++)
                model.append({ modelData: next[i] })
        }
        holder.keys = nextKeys
        if (slopWindow.padRow >= model.count)
            slopWindow.padRow = Math.max(0, model.count - 1)
    }

    readonly property var blockedSource: slopWindow.api ? slopWindow.api.aiSlopBlocked : []
    // Newest unblock first.
    readonly property var unblockedSource:
        slopWindow.api ? slopWindow.api.aiSlopAllowed.slice().reverse() : []
    onBlockedSourceChanged: slopWindow.sync(blockedItems, slopWindow.blockedSource, blockedItems)
    onUnblockedSourceChanged: slopWindow.sync(unblockedItems, slopWindow.unblockedSource, unblockedItems)
    Component.onCompleted: {
        slopWindow.sync(blockedItems, slopWindow.blockedSource, blockedItems)
        slopWindow.sync(unblockedItems, slopWindow.unblockedSource, unblockedItems)
    }

    ListModel { id: blockedItems; property var keys: [] }
    ListModel { id: unblockedItems; property var keys: [] }

    // ── Frame: the settings panel's ─────────────────────────────────────────
    parent: Overlay.overlay
    width: Math.min(parent.width * 0.62, 940)
    height: Math.min(parent.height * 0.62, 600)
    x: (parent.width - width) / 2
    y: (parent.height - height) / 2
    modal: true; focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    padding: 0

    Overlay.modal: Rectangle { color: Theme.dim }

    // CloseOnEscape needs the popup to hold the focus, and the filter box
    // letting go of it (its own Escape) leaves it nowhere -- so a second
    // Escape did nothing. While the box is not being typed in, Escape here
    // closes this window and only this one.
    Shortcut {
        sequence: "Escape"
        enabled: slopWindow.visible && !searchBox.editing
        onActivated: slopWindow.close()
    }

    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 160; easing.type: Easing.OutCubic }
        NumberAnimation { property: "scale"; from: 0.97; to: 1; duration: 160; easing.type: Easing.OutCubic }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 120 }
    }

    background: Rectangle {
        color: Theme.bgPanel
        radius: 20
        border.color: Theme.borderQuiet
        border.width: 1
    }

    contentItem: RowLayout {
        spacing: 0

        // ── LEFT COLUMN: sections ────────────────────────────────────────────
        Rectangle {
            id: sidebar
            Layout.preferredWidth: 230
            Layout.fillHeight: true
            color: Theme.bgSunken
            radius: 20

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
                    text: "AI SLOP FILTER"
                    color: Theme.textFaint; font.pixelSize: 12; font.bold: true; font.letterSpacing: 2
                }

                Column {
                    width: parent.width - 25
                    spacing: 6

                    Repeater {
                        model: slopWindow.sections
                        delegate: Rectangle {
                            id: sectionButton
                            required property string modelData

                            readonly property bool active:
                                slopWindow.activeSection === sectionButton.modelData
                            readonly property int count: sectionButton.modelData === "Blocked"
                                                         ? blockedItems.count : unblockedItems.count

                            width: parent.width; height: 40; radius: 8
                            color: sectionButton.active ? Theme.bgActive
                                 : (sectionArea.containsMouse ? Theme.bgRaised : "transparent")

                            Rectangle {
                                anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                                width: 3; height: 20; radius: 2
                                color: Theme.accent
                                visible: sectionButton.active
                            }

                            Text {
                                anchors { left: parent.left; leftMargin: 18; verticalCenter: parent.verticalCenter }
                                text: sectionButton.modelData
                                font.pixelSize: 14
                                font.bold: sectionButton.active
                                color: sectionButton.active ? Theme.textPrimary : Theme.textMuted
                            }

                            Text {
                                anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
                                text: sectionButton.count
                                visible: sectionButton.modelData !== "Blocked"
                                         || !(slopWindow.api && slopWindow.api.aiSlopBlockedLoading)
                                         || blockedItems.count > 0
                                font.pixelSize: 12; font.bold: true
                                color: Theme.textFaint
                            }

                            MouseArea {
                                id: sectionArea
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: slopWindow.activeSection = sectionButton.modelData
                            }
                        }
                    }
                }
            }

            // Back to the settings panel underneath.
            Text {
                id: backLink
                anchors { left: parent.left; bottom: parent.bottom; margins: 25 }
                text: "‹  SETTINGS"
                color: backHover.hovered ? Theme.textPrimary : Theme.textFaint
                font.pixelSize: 11; font.bold: true; font.letterSpacing: 2
                HoverHandler { id: backHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: slopWindow.close() }
            }
        }

        Rectangle {
            Layout.preferredWidth: 1; Layout.fillHeight: true
            color: Theme.divider
        }

        // ── RIGHT PANE: the active section ───────────────────────────────────
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            // Close button
            Rectangle {
                anchors { top: parent.top; right: parent.right; margins: 20 }
                z: 5
                width: 32; height: 32; radius: 8
                color: closeArea.containsMouse ? Theme.bgEmphasis : "transparent"
                Text { anchors.centerIn: parent; text: "✕"; color: Theme.textMuted; font.pixelSize: 14 }
                MouseArea {
                    id: closeArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: slopWindow.close()
                }
            }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 35
                spacing: 18

                Text {
                    Layout.fillWidth: true
                    Layout.rightMargin: 40
                    text: slopWindow.activeSection === "Blocked" ? "Blocked games" : "Unblocked games"
                    color: Theme.textPrimary; font.pixelSize: 24; font.bold: true
                }

                Text {
                    Layout.fillWidth: true
                    text: slopWindow.activeSection === "Blocked"
                          ? "Games kept out of Recommendations and Browse because their Steam AI "
                            + "disclosure or IGDB says their art, voices or writing were "
                            + "AI-generated, plus any you marked. Unblock one to see it again."
                          : "Games you unblocked. The filter lets them through until you block "
                            + "them again."
                    color: Theme.textMuted; font.pixelSize: 14
                    wrapMode: Text.WordWrap
                }

                SearchField {
                    id: searchBox
                    Layout.preferredWidth: 300
                    placeholderText: "Filter by name"
                    // A new filter starts the pad from the top of what is left.
                    onTextChanged: {
                        const rows = slopWindow.shownRows()
                        slopWindow.padRow = rows.length > 0 ? rows[0] : 0
                    }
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
                        visible: slopWindow.activeList.model.count === 0
                                 || slopWindow.shownRows().length === 0
                        text: {
                            if (slopWindow.activeList.model.count > 0)
                                return "No game here matches “" + searchBox.text.trim() + "”."
                            if (slopWindow.activeSection === "Unblocked")
                                return "Nothing unblocked.\nUnblock a game from the Blocked list to let it through."
                            if (slopWindow.api && slopWindow.api.aiSlopBlockedLoading)
                                return "Loading…"
                            return "Nothing blocked yet.\nGames are checked as Browse shows them and "
                                   + "when the catalog refreshes."
                        }
                        horizontalAlignment: Text.AlignHCenter
                        color: Theme.textFaint; font.pixelSize: 14
                        wrapMode: Text.WordWrap
                    }

                    ListView {
                        id: blockedView
                        anchors.fill: parent
                        anchors.margins: 10
                        clip: true
                        visible: slopWindow.activeSection === "Blocked"
                        model: blockedItems
                        delegate: gameRow
                        remove: rowRemove
                        removeDisplaced: rowDisplaced
                        ScrollBar.vertical: VortexScrollBar { }
                    }

                    ListView {
                        id: unblockedView
                        anchors.fill: parent
                        anchors.margins: 10
                        clip: true
                        visible: slopWindow.activeSection === "Unblocked"
                        model: unblockedItems
                        delegate: gameRow
                        remove: rowRemove
                        removeDisplaced: rowDisplaced
                        ScrollBar.vertical: VortexScrollBar { }
                    }
                }
            }
        }
    }

    // A row leaving rises a little and fades; the rows under it close up.
    Transition {
        id: rowRemove
        ParallelAnimation {
            NumberAnimation { property: "opacity"; to: 0; duration: 240; easing.type: Easing.OutCubic }
            NumberAnimation { property: "x"; to: 24; duration: 260; easing.type: Easing.OutCubic }
        }
    }
    Transition {
        id: rowDisplaced
        SequentialAnimation {
            PauseAnimation { duration: 140 }
            NumberAnimation { property: "y"; duration: 280; easing.type: Easing.OutCubic }
        }
    }

    // One row: the game, why it is blocked, and the section's button. Rows
    // the search filters out fold to nothing rather than leave the model, so
    // the pad's row numbers stay the model's.
    Component {
        id: gameRow

        Item {
            id: row
            required property var modelData
            required property int index

            readonly property bool shown: slopWindow.matches(row.modelData.name)
            readonly property bool padFocused:
                slopWindow.padShowing && slopWindow.padRow === row.index
            readonly property bool blockedSection: row.ListView.view === blockedView

            width: ListView.view ? ListView.view.width - 14 : 0
            height: row.shown ? 62 : 0
            visible: row.shown

            Rectangle {
                anchors { fill: parent; bottomMargin: 6 }
                radius: 8
                color: Theme.bgSurface
                border.width: row.padFocused ? 2 : 0
                border.color: Theme.focusRing

                MouseArea {
                    id: rowHover
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.NoButton
                }

                Column {
                    anchors {
                        left: parent.left; leftMargin: 16
                        right: ownedPill.visible ? ownedPill.left : actionButton.left
                        rightMargin: 14
                        verticalCenter: parent.verticalCenter
                    }
                    spacing: 3

                    Text {
                        width: parent.width
                        text: row.modelData.name || ""
                        color: Theme.textBody; font.pixelSize: 14
                        elide: Text.ElideRight
                    }
                    Text {
                        width: parent.width
                        text: row.modelData.why || ""
                        color: Theme.textFaint; font.pixelSize: 11
                        elide: Text.ElideRight
                    }
                }

                Rectangle {
                    id: ownedPill
                    anchors { right: actionButton.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    visible: row.modelData.owned === true
                    width: ownedText.implicitWidth + 16; height: 20; radius: 10
                    color: Theme.overlayPositive
                    Text {
                        id: ownedText
                        anchors.centerIn: parent
                        text: "IN LIBRARY"
                        color: Theme.textPrimary
                        font.pixelSize: 9; font.bold: true; font.letterSpacing: 1
                    }
                }

                // The Removed games page's RESTORE button, in this list's words.
                Rectangle {
                    id: actionButton
                    anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    width: 112; height: 28; radius: 14
                    color: actionArea.containsMouse ? Theme.accent : "transparent"
                    border.color: actionArea.containsMouse ? Theme.focusRing : Theme.borderControl
                    border.width: 1
                    opacity: rowHover.containsMouse || actionArea.containsMouse
                             || row.padFocused ? 1.0 : 0.55

                    Text {
                        anchors.centerIn: parent
                        text: row.blockedSection ? "UNBLOCK" : "BLOCK AGAIN"
                        color: actionArea.containsMouse ? Theme.textInverse : Theme.textSecondary
                        font.pixelSize: 10; font.bold: true; font.letterSpacing: 1
                    }

                    MouseArea {
                        id: actionArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            slopWindow.padRow = row.index
                            slopWindow.act(row.modelData)
                        }
                    }
                }
            }
        }
    }
}
