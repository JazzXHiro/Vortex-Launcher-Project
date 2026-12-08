pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Vortex

// The Browse tab: a search box over the whole IGDB catalog and a grid of what
// it finds -- or, before anything is typed, rails of what just came out and
// what is still to come. Everything
// past the cover -- description, screenshots, reviews -- is BrowseDetails'
// job, fetched only when a result is opened.
Item {
    id: page

    property var api: vortexApi

    // False while another tab shows: the covers are let go then, and come
    // back from their thumbnails on return.
    property bool current: true
    // Set by the background trim (background_trim.h) while the launcher is
    // minimised or a game has the screen.
    property bool backgrounded: false

    // Same as coverThumb() in main.qml.
    function coverThumb(url) {
        if (!page.current || page.backgrounded)
            return ""
        const text = String(url || "")
        if (typeof coverThumbs === "undefined" || !coverThumbs
                || !/^(file|https?):/i.test(text))
            return text
        return "image://coverthumb/" + encodeURIComponent(text)
    }

    // Mirrors root.igdbConfigured; credentialStatus() is not bindable.
    property bool igdbConfigured: false
    property bool padActive: false
    property bool padInControl: false
    // A controller is plugged in, whoever moved last; the search box's Y
    // shows on that.
    property bool padConnected: false
    // main.qml's glowStage, which the cards' hover glows are drawn on.
    property Item glowStage: null
    // The results grid's card size, from main.qml's size slider. The rails
    // size themselves to the room they have instead.
    property int cardCoverWidth: 204
    property int cardCoverHeight: 306
    property int cardMinCellWidth: 238
    readonly property bool mouseInControl: !page.padInControl

    // main.qml steers whichever view is showing with the pad like any other
    // tab's grid: the search results grid, or the rail the pad is on --
    // whichever has cards, if the other is empty.
    property string railFocus: "new"
    readonly property Item grid: !page.showingNew ? browseGrid
        : (page.railFocus === "upcoming" && upcomingRail.list.count > 0)
          || newRail.list.count === 0 ? upcomingRail.list : newRail.list

    // Pad up or down on a rail: over to the other one, onto the card nearest
    // the one left behind on screen.
    function stepRail(direction) {
        const from = page.grid
        const to = from === newRail.list && direction === "down" ? upcomingRail.list
                 : from === upcomingRail.list && direction === "up" ? newRail.list
                 : null
        if (!to || to.count === 0)
            return
        const screenX = from.currentIndex >= 0
                      ? from.currentIndex * page.railPitch - from.contentX
                      : -from.contentX
        const target = Math.max(0, Math.min(to.count - 1,
                                            Math.round((screenX + to.contentX) / page.railPitch)))
        from.currentIndex = -1
        page.railFocus = to === upcomingRail.list ? "upcoming" : "new"
        to.currentIndex = target
        to.positionViewAtIndex(target, ListView.Contain)
    }

    // Rail card size. Both rails share it, and it shrinks from three quarters
    // of a grid card toward 150 px covers so two rails fit under the search
    // box without a page scroll, which would fight the rails' own wheel.
    readonly property int railPopRoom: 12
    readonly property int railTitleHeight: 14
    readonly property int railTextHeight: 50
    readonly property int railsShown:
        (newRail.list.count > 0 ? 1 : 0) + (upcomingRail.list.count > 0 ? 1 : 0)
    readonly property int railCoverHeight: {
        const shown = Math.max(1, page.railsShown)
        // The launcher page's bottom margin, as the grid keeps it.
        const room = page.height - railColumn.y - 40 - (shown - 1) * railColumn.spacing
        const perRail = room / shown - page.railTitleHeight - 8 - page.railPopRoom
                        - page.railTextHeight
        return Math.max(150, Math.min(270, Math.floor(perRail)))
    }
    readonly property int railCardWidth: Math.round(page.railCoverHeight * 2 / 3)
    readonly property int railCardHeight: page.railCoverHeight + page.railTextHeight
    readonly property int railPitch: page.railCardWidth + newRail.list.spacing

    // card is the delegate clicked, so the details page can open from it.
    signal openRequested(var item, Item card)
    signal settingsRequested()

    function focusSearch() {
        searchBox.focusField()
    }
    readonly property bool searchEditing: searchBox.editing
    function releaseSearch() {
        searchBox.release()
    }

    readonly property string query: searchBox.text.trim()
    readonly property var results: page.api && page.api.browseResults ? page.api.browseResults : []
    readonly property bool searching: !!page.api && page.api.browseSearching
    // With the box empty the rails of new and upcoming releases replace the grid.
    readonly property bool showingNew: page.query.length === 0
    readonly property var newReleases:
        page.api && page.api.browseNewReleases ? page.api.browseNewReleases : []
    readonly property bool newLoading: !!page.api && page.api.browseNewReleasesLoading
    readonly property var upcoming:
        page.api && page.api.browseUpcoming ? page.api.browseUpcoming : []
    readonly property bool upcomingLoading: !!page.api && page.api.browseUpcomingLoading

    // The views' models, handed over here rather than bound, so answerStamp
    // is always set before the cards for an answer are made. Cards made just
    // after it rise and fade in one after another; cards made later, by
    // scrolling, simply appear. Each view is handed only its own answer, so
    // one rail arriving does not restart the other.
    property var gridModel: []
    property var railModel: []
    property var upcomingModel: []
    property double answerStamp: 0
    function showResults() {
        page.answerStamp = Date.now()
        page.gridModel = page.showingNew ? [] : page.results
    }
    function showNew() {
        page.answerStamp = Date.now()
        page.railModel = page.showingNew ? page.newReleases : []
    }
    function showUpcoming() {
        page.answerStamp = Date.now()
        page.upcomingModel = page.showingNew ? page.upcoming : []
    }
    function showAnswer() {
        page.showResults()
        page.showNew()
        page.showUpcoming()
    }
    onResultsChanged: page.showResults()
    onNewReleasesChanged: page.showNew()
    onUpcomingChanged: page.showUpcoming()
    onShowingNewChanged: page.showAnswer()

    // The bridge ignores repeat calls, so every way onto the tab can ask.
    function refreshNew() {
        if (page.api && page.visible && page.igdbConfigured) {
            page.api.loadNewReleases()
            page.api.loadUpcoming()
        }
    }
    Component.onCompleted: {
        page.showAnswer()
        page.refreshNew()
    }
    // Coming back to the tab replays the pop-in of whichever view is up. Its
    // cards are kept while the tab is away, so there is no new answer to stamp.
    signal shown()
    onVisibleChanged: {
        page.refreshNew()
        if (page.visible)
            page.shown()
    }
    onIgdbConfiguredChanged: page.refreshNew()

    // Waits out a burst of typing before asking IGDB. Each keystroke would
    // otherwise be its own request -- the bridge drops the stale answers, but
    // there is no reason to send them in the first place.
    Timer {
        id: debounce
        interval: 250
        onTriggered: page.runSearch()
    }

    function runSearch() {
        debounce.stop()
        if (!page.api) return
        if (page.query.length === 0)
            page.api.clearBrowse()
        else
            page.api.searchCatalog(page.query)
    }

    Column {
        id: header
        anchors { top: parent.top; horizontalCenter: parent.horizontalCenter }
        spacing: 14
        width: Math.min(parent.width, 640)

        SearchField {
            id: searchBox
            width: parent.width
            height: 48
            fontSize: 16
            placeholderText: "Search any game on IGDB"
            padButton: "Y"
            padShown: page.padConnected
            enabled: page.igdbConfigured
            onTextChanged: debounce.restart()
            onAccepted: page.runSearch()
        }

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            // Faded rather than hidden, so it keeps its room and the grid
            // under it does not jump down as an answer arrives. The rails
            // carry their own titles, so they take its room instead.
            visible: !page.showingNew
            opacity: page.results.length > 0 && !page.searching ? 1.0 : 0.0
            Behavior on opacity { NumberAnimation { duration: 300; easing.type: Easing.OutCubic } }
            text: page.results.length + (page.results.length === 1 ? " RESULT" : " RESULTS")
            color: Theme.textFaint
            font.pixelSize: 11; font.bold: true; font.letterSpacing: 2
        }
    }

    // ── States ──────────────────────────────────────────────────────────────
    Column {
        anchors.centerIn: parent
        spacing: 18
        opacity: (page.showingNew ? page.railsShown === 0 : browseGrid.count === 0) ? 1.0 : 0.0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            horizontalAlignment: Text.AlignHCenter
            color: Theme.textGhost
            font.pixelSize: 16; font.bold: true; font.letterSpacing: 2
            text: {
                if (!page.igdbConfigured)
                    return "BROWSE NEEDS IGDB KEYS\nAdd them in Settings to search the catalog"
                if (page.showingNew) {
                    if (page.newLoading || page.upcomingLoading)
                        return "LOADING RELEASES…"
                    const status = page.api ? page.api.browseNewReleasesStatus
                                              || page.api.browseUpcomingStatus : ""
                    if (status !== "")
                        return status.toUpperCase()
                } else if (page.searching) {
                    return "SEARCHING…"
                } else if (page.api && page.api.browseStatus !== "") {
                    return page.api.browseStatus.toUpperCase()
                }
                return "SEARCH FOR ANY GAME\nSee its details, screenshots and reviews"
            }
        }

        Rectangle {
            id: settingsLink
            readonly property bool hovered: settingsLinkArea.containsMouse && page.mouseInControl
            anchors.horizontalCenter: parent.horizontalCenter
            visible: !page.igdbConfigured
            width: settingsLinkLabel.implicitWidth + 44; height: 35; radius: 17
            color: settingsLink.hovered ? Theme.accent : Theme.bgRaised
            border.color: settingsLink.hovered ? Theme.focusRing : Theme.borderControl

            Text {
                id: settingsLinkLabel
                anchors.centerIn: parent
                text: "OPEN SETTINGS"
                font.pixelSize: 12; font.bold: true; font.letterSpacing: 1
                color: settingsLink.hovered ? Theme.textInverse : Theme.textMuted
            }
            MouseArea {
                id: settingsLinkArea
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: page.settingsRequested()
            }
        }
    }

    // ── Results ─────────────────────────────────────────────────────────────
    GridView {
        id: browseGrid
        anchors { top: header.bottom; topMargin: 24; left: parent.left; right: parent.right; bottom: parent.bottom }
        clip: true
        // Elastic gutters, as on the library grid.
        readonly property int minCellWidth: page.cardMinCellWidth
        readonly property int columns:
            Math.max(1, Math.floor(browseGrid.width / browseGrid.minCellWidth))

        cellWidth: browseGrid.width > 0
                   ? Math.floor(browseGrid.width / browseGrid.columns)
                   : browseGrid.minCellWidth
        cellHeight: page.cardCoverHeight + 80
        // The launcher page's bottom margin, moved inside the scroll range as
        // on the library grid.
        bottomMargin: 40
        visible: !page.showingNew
        // Empty while the rail is up, so each card belongs to one view only.
        model: page.gridModel
        currentIndex: -1
        delegate: resultCard

        ScrollBar.vertical: VortexScrollBar { }
        WheelScroller { view: browseGrid }

        // A new answer is a new array; start from the top of it.
        onModelChanged: {
            browseGrid.contentY = 0
            browseGrid.currentIndex = page.padActive && browseGrid.count > 0 ? 0 : -1
        }
    }

    // ── New releases and upcoming ───────────────────────────────────────────
    Column {
        id: railColumn
        anchors { top: header.bottom; topMargin: 16; left: parent.left; right: parent.right }
        spacing: 8
        visible: page.showingNew

        BrowseRail {
            id: newRail
            width: railColumn.width
            title: "NEW RELEASES"
            cards: page.railModel
            card: resultCard
            mouseInControl: page.mouseInControl
            padActive: page.padActive
            popRoom: page.railPopRoom
            titleHeight: page.railTitleHeight
            cardWidth: page.railCardWidth
            coverHeight: page.railCoverHeight
            cardHeight: page.railCardHeight
            pitch: page.railPitch
        }

        BrowseRail {
            id: upcomingRail
            width: railColumn.width
            title: "UPCOMING"
            cards: page.upcomingModel
            card: resultCard
            mouseInControl: page.mouseInControl
            padActive: page.padActive
            popRoom: page.railPopRoom
            titleHeight: page.railTitleHeight
            cardWidth: page.railCardWidth
            coverHeight: page.railCoverHeight
            cardHeight: page.railCardHeight
            pitch: page.railPitch
        }
    }

    // One card for every view. Only the grid or the rails have models at
    // once, so page.showingNew says which kind a card is in.
    Component {
        id: resultCard

        Item {
            id: resultDelegate
            required property var modelData
            required property int index

            readonly property Item view: page.showingNew ? resultDelegate.ListView.view
                                                         : browseGrid
            // The rails' cards are the smaller size.
            readonly property bool compact: page.showingNew
            // Each rail keeps a current card; only the one the pad is on lights.
            readonly property bool highlighted:
                (resultArea.containsMouse && page.mouseInControl)
                || (resultDelegate.view === page.grid
                    && resultDelegate.view.currentIndex === resultDelegate.index
                    && page.padInControl)

            width: resultDelegate.compact ? page.railCardWidth : page.cardCoverWidth
            // On a rail the card spans its height, leaving the pop room
            // above and below the centred cover.
            height: resultDelegate.compact ? page.railCardHeight + 2 * page.railPopRoom
                                           : page.cardCoverHeight + 55

            // Part of a fresh answer: rise and fade in, a beat after the card
            // before it, as BrowseDetails' sections do.
            transform: Translate { id: enterShift }
            function popIn(beat) {
                enterPause.duration = Math.max(0, Math.min(beat, 12)) * 40
                enterAnim.stop()
                resultDelegate.opacity = 0
                enterShift.y = 18
                enterAnim.start()
            }
            Component.onCompleted: {
                if (Date.now() - page.answerStamp <= 250)
                    resultDelegate.popIn(resultDelegate.index)
            }
            // A tab switch back: counted from the first card in view, so a
            // scrolled rail or grid does not wait out the cards before it.
            Connections {
                target: page
                function onShown() {
                    if (page.showingNew)
                        resultDelegate.popIn(Math.floor((resultDelegate.x
                                                         - resultDelegate.view.contentX)
                                                        / page.railPitch))
                    else
                        resultDelegate.popIn(resultDelegate.index
                            - Math.floor(browseGrid.contentY / browseGrid.cellHeight)
                              * browseGrid.columns)
                }
            }
            SequentialAnimation {
                id: enterAnim
                PauseAnimation { id: enterPause }
                ParallelAnimation {
                    NumberAnimation {
                        target: resultDelegate; property: "opacity"
                        to: 1.0; duration: 380; easing.type: Easing.OutCubic
                    }
                    NumberAnimation {
                        target: enterShift; property: "y"
                        to: 0; duration: 380; easing.type: Easing.OutCubic
                    }
                }
            }

            CoverGlow {
                target: resultCard
                stage: page.glowStage
                source: resultCover
                lit: resultDelegate.highlighted
            }

            Column {
                anchors.centerIn: parent
                spacing: resultDelegate.compact ? 10 : 12

                Rectangle {
                    id: resultCard
                    width: resultDelegate.width
                    height: resultDelegate.compact ? page.railCoverHeight : page.cardCoverHeight
                    radius: 8
                    color: Theme.bgSurface
                    border.width: 2
                    border.color: Theme.borderMuted
                    clip: true
                    // See RoundedCorners.qml.
                    layer.enabled: true
                    layer.smooth: true
                    layer.effect: RoundedCorners { radius: resultCard.radius }

                    CoverImage {
                        id: resultCover
                        anchors.fill: parent
                        // Through the thumbnail provider (see coverThumb() in
                        // main.qml), at the card's size: decoding every result at
                        // full resolution cost several MB a card and the time to
                        // match. Fades in on first appearance (CoverImage.qml).
                        source: page.coverThumb(resultDelegate.modelData.coverUrl)
                        fillMode: Image.PreserveAspectCrop
                        sourceSize: Qt.size(resultCard.width, resultCard.height)
                    }

                    Text {
                        anchors.centerIn: parent
                        visible: resultCover.status !== Image.Ready
                        text: resultCover.status === Image.Loading ? "" : "NO ART"
                        color: Theme.textFaint
                        font.pixelSize: 12
                    }

                    Rectangle {
                        anchors { left: parent.left; top: parent.top; margins: 10 }
                        visible: resultDelegate.modelData.owned === true
                        width: ownedLabel.implicitWidth + 16; height: 22; radius: 11
                        color: Theme.overlayPositive
                        Text {
                            id: ownedLabel
                            anchors.centerIn: parent
                            text: "IN LIBRARY"
                            color: Theme.textPrimary
                            font.pixelSize: 10; font.bold: true; font.letterSpacing: 1
                        }
                    }

                    scale: resultDelegate.highlighted ? 1.04 : 1.0
                    Behavior on scale { NumberAnimation { duration: 200; easing.type: Easing.OutQuart } }
                }

                Column {
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 4

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: resultDelegate.width - 20
                        text: resultDelegate.modelData.name
                        color: resultDelegate.highlighted ? Theme.textPrimary : Theme.textBody
                        font.pixelSize: resultDelegate.compact ? 13 : 15
                        font.weight: Font.DemiBold
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideRight
                    }

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: resultDelegate.width - 20
                        // The rails are about when, so they get the full date.
                        text: [page.showingNew ? resultDelegate.modelData.releaseDate
                                               : resultDelegate.modelData.year,
                               resultDelegate.modelData.developer]
                                  .filter(function (part) { return !!part }).join("  ·  ")
                        color: Theme.textFaint
                        font.pixelSize: 11
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideRight
                    }
                }
            }

            MouseArea {
                id: resultArea
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    if (page.padActive)
                        resultDelegate.view.currentIndex = resultDelegate.index
                    page.openRequested(resultDelegate.modelData, resultDelegate)
                }
            }
        }
    }
}
