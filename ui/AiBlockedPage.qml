pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Vortex

// Settings' "AI blocked games" section, two lists: the games the AI slop filter
// is hiding now, each with Unblock, and the ones the user unblocked, each with
// Block again.
//
// The bridge reads the list fresh each time the section is shown
// (ai_disclosure.py --list).
// Each section is a local copy of the bridge's list, so a game taken off it
// slides out while the rest close up, rather than the list being rebuilt and
// thrown back to the top.
Item {
    id: slopWindow

    property var api: vortexApi
    readonly property var sections: ["Blocked", "Unblocked"]
    property string activeSection: "Blocked"

    // The section is the one on show.
    property bool current: false
    onCurrentChanged: if (slopWindow.current) slopWindow.refresh()
    // How wide its lines run.
    property real lineWidth: 860
    readonly property bool searching: searchBox.editing

    // ── Controller ──────────────────────────────────────────────────────────
    // SettingsWindow hands the pad's input here while it is on this page:
    // up/down walk the rows, left/right switch list, A is the row's button.
    property bool padShowing: false
    property int padRow: 0

    readonly property ListView activeList:
        slopWindow.activeSection === "Blocked" ? blockedView : unblockedView

    function refresh() {
        slopWindow.activeSection = "Blocked"
        slopWindow.padRow = 0
        searchBox.clear()
        slopWindow.syncBlocked()
        // One already under way will do.
        if (slopWindow.api && !slopWindow.api.aiSlopBlockedLoading)
            slopWindow.api.loadAiSlopBlocked()
    }

    function matches(name) {
        const query = searchBox.text.trim().toLowerCase()
        return query.length === 0 || String(name || "").toLowerCase().indexOf(query) >= 0
    }

    // False when there is nothing further left, so the pad leaves the page.
    function padNavigate(direction) {
        if (direction === "left" && slopWindow.activeSection === "Blocked")
            return false
        if (direction === "left" || direction === "right") {
            slopWindow.activeSection = direction === "left" ? "Blocked" : "Unblocked"
            return true
        }
        const count = slopWindow.activeList.count
        if (count === 0)
            return true
        slopWindow.padRow = Math.max(0, Math.min(count - 1, slopWindow.padRow + (direction === "down" ? 1 : -1)))
        slopWindow.activeList.positionViewAtIndex(slopWindow.padRow, ListView.Contain)
        return true
    }

    function padAccept() {
        if (slopWindow.padRow >= slopWindow.activeList.count)
            return
        slopWindow.act(slopWindow.activeList.model.get(slopWindow.padRow).modelData)
    }

    // True when B was used here, to let go of the search box.
    function padBack() {
        if (!searchBox.editing)
            return false
        searchBox.release()
        return true
    }

    function padFocusSearch() {
        searchBox.focusField()
    }

    // Unblock or Block again, by section. The pad stays on the same row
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
    // those (animated), and one that is the same but for a row's details
    // changes just that row; anything else is a fresh list. One role, modelData.
    //
    // The list runs to hundreds, and everything reading the model's count runs
    // again each time it changes, so rows go in all at once. Only the rows the
    // search leaves are in it: rows folded to nothing would all be built. A
    // changed search is a fresh list, however much shorter.
    function cardKey(game) {
        return (game.steamAppId || 0) + ":" + (game.igdbId || 0) + ":" + (game.name || "")
    }
    function rowText(game) {
        return (game.why || "") + "|" + (game.owned === true) + "|" + (game.marked === true)
               + "|" + (game.flagged === true)
    }
    function sync(model, games, fresh) {
        const all = games || []
        const next = all.filter(game => slopWindow.matches(game.name))
        model.total = all.length
        const nextKeys = next.map(slopWindow.cardKey)
        const nextTexts = next.map(slopWindow.rowText)
        const oldKeys = model.keys
        if (nextKeys.length === oldKeys.length && nextKeys.every((key, i) => key === oldKeys[i])) {
            for (let i = 0; i < next.length; i++)
                if (nextTexts[i] !== model.texts[i])
                    model.set(i, { modelData: next[i] })
            model.texts = nextTexts
            return
        }
        let removal = !fresh && nextKeys.length < oldKeys.length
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
            model.append(next.map(game => ({ modelData: game })))
        }
        model.keys = nextKeys
        model.texts = nextTexts
        if (slopWindow.padRow >= model.count)
            slopWindow.padRow = Math.max(0, model.count - 1)
    }

    readonly property var blockedSource: slopWindow.api ? slopWindow.api.aiSlopBlocked : []
    // Newest unblock first.
    readonly property var unblockedSource:
        slopWindow.api ? slopWindow.api.aiSlopAllowed.slice().reverse() : []
    // The answer can land once another section is up: it waits for this one.
    function syncBlocked() { slopWindow.sync(blockedItems, slopWindow.blockedSource, false) }
    onBlockedSourceChanged: if (slopWindow.current) slopWindow.syncBlocked()
    onUnblockedSourceChanged: slopWindow.sync(unblockedItems, slopWindow.unblockedSource, false)
    Component.onCompleted: {
        slopWindow.sync(unblockedItems, slopWindow.unblockedSource, false)
    }

    ListModel { id: blockedItems; property var keys: []; property var texts: []; property int total: 0 }
    ListModel { id: unblockedItems; property var keys: []; property var texts: []; property int total: 0 }

    ColumnLayout {
        anchors { top: parent.top; topMargin: 28; bottom: parent.bottom }
        width: slopWindow.lineWidth
        spacing: 16

        Text {
            Layout.fillWidth: true
            text: "AI blocked games"
            color: Theme.textPrimary
            font.pixelSize: 21; font.weight: Font.Bold; font.letterSpacing: -0.3
        }

        Text {
            Layout.fillWidth: true
            Layout.maximumWidth: 620
            text: slopWindow.api && !slopWindow.api.aiSlopFilter
                  ? "The filter is off, so these games can show up. Turn on \u201CHide AI slop\u201D "
                    + "in Recommendations to keep them out."
                  : slopWindow.activeSection === "Blocked"
                  ? "Games kept out of Recommendations and Browse because their Steam AI "
                    + "disclosure or IGDB says their art, voices or writing were "
                    + "AI-generated, plus any you marked. Unblock one to see it again."
                  : "Games you unblocked. The filter lets them through until you block "
                    + "them again."
            color: Theme.textSecondary; font.pixelSize: 16
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 16
            SegmentedPicker {
                readonly property bool blockedKnown:
                    !(slopWindow.api && slopWindow.api.aiSlopBlockedLoading) || blockedItems.total > 0
                options: [
                    { value: "Blocked", label: blockedKnown ? "Blocked (" + blockedItems.total + ")" : "Blocked" },
                    { value: "Unblocked", label: "Unblocked (" + unblockedItems.total + ")" }
                ]
                value: slopWindow.activeSection
                onPicked: value => slopWindow.activeSection = value
            }
            Item { Layout.fillWidth: true }
            SearchField {
                id: searchBox
                Layout.preferredWidth: 240
                Layout.minimumWidth: 120
                implicitHeight: 44
                fontSize: 15
                placeholderText: "Filter by name"
                // A new filter starts the pad from the top of what is left.
                onTextChanged: {
                    slopWindow.sync(blockedItems, slopWindow.blockedSource, true)
                    slopWindow.sync(unblockedItems, slopWindow.unblockedSource, true)
                    slopWindow.padRow = 0
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 1
            color: Theme.divider
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            Text {
                y: 12
                width: Math.min(620, parent.width)
                visible: slopWindow.activeList.count === 0
                text: {
                    if (slopWindow.activeList.model.total > 0)
                        return "No game here matches \u201C" + searchBox.text.trim() + "\u201D."
                    if (slopWindow.activeSection === "Unblocked")
                        return "Nothing unblocked. Unblock a game from the Blocked list to let it through."
                    if (slopWindow.api && slopWindow.api.aiSlopBlockedLoading)
                        return "Loading\u2026"
                    return "Nothing blocked yet. Games are checked as Browse shows them and "
                           + "when the catalog refreshes."
                }
                color: Theme.textSecondary; font.pixelSize: 16
                wrapMode: Text.WordWrap
            }

            ListView {
                id: blockedView
                anchors.fill: parent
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

    // One row: the game, why it is blocked, and the section's button.
    Component {
        id: gameRow

        Item {
            id: row
            required property var modelData
            required property int index

            readonly property bool padFocused:
                slopWindow.padShowing && slopWindow.padRow === row.index
            readonly property bool blockedSection: row.ListView.view === blockedView

            width: ListView.view ? ListView.view.width - 14 : 0
            height: 68

            Column {
                anchors {
                    left: parent.left
                    right: ownedText.visible ? ownedText.left : actionButton.left
                    rightMargin: 16
                    verticalCenter: parent.verticalCenter
                }
                spacing: 3
                Text {
                    width: parent.width
                    text: row.modelData.name || ""
                    color: Theme.textPrimary
                    font.pixelSize: 16; font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
                Text {
                    width: parent.width
                    visible: text !== ""
                    text: row.modelData.why || ""
                    color: Theme.textSecondary; font.pixelSize: 14
                    elide: Text.ElideRight
                }
            }

            Text {
                id: ownedText
                anchors { right: actionButton.left; rightMargin: 16; verticalCenter: parent.verticalCenter }
                visible: row.modelData.owned === true
                text: "In library"
                color: Theme.textSecondary
                font.pixelSize: 14
            }

            PillButton {
                id: actionButton
                anchors { right: parent.right; rightMargin: 4; verticalCenter: parent.verticalCenter }
                size: 38
                text: row.blockedSection ? "Unblock" : "Block again"
                focused: row.padFocused
                onClicked: {
                    slopWindow.padRow = row.index
                    slopWindow.act(row.modelData)
                }
            }

            Rectangle {
                anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                height: 1
                color: Theme.divider
            }
        }
    }
}
