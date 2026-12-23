pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Vortex

// One titled, sideways-scrolling row of covers on the Browse tab, with edge
// arrows for the mouse, that folds to its title from a chevron beside it.
// BrowsePage stacks three -- new releases, upcoming and newly announced --
// and hands them all the same card, sized by the page so the rows match.
Item {
    id: rail

    property string title
    property var cards: []
    property Component card
    property bool mouseInControl: true
    property bool padActive: false

    // Padded out past the cards on every side so a highlighted cover can
    // grow without being clipped, as BrowseDetails' screenshot strip does.
    property int popRoom: 12
    property int titleHeight: 14
    property int cardWidth: 180
    property int coverHeight: 270
    property int cardHeight: 320
    property int pitch: rail.cardWidth + railList.spacing

    readonly property ListView list: railList

    // The rail's own copy of `cards`, so a card can leave without the rest
    // being rebuilt. A new answer from the bridge is a new array either way;
    // when it is the old one with cards taken out -- the AI slop filter
    // finding a game after the rail is up, a game marked as AI slop -- only
    // those cards go, sliding up and fading while the ones after them close
    // the gap. Anything else is a fresh rail, rebuilt from the front.
    // One role, named modelData, so the page's card reads it as it would an
    // array's element.
    ListModel { id: railItems }
    property var shownKeys: []
    function cardKey(card) {
        return card && card.igdbId !== undefined ? String(card.igdbId) : JSON.stringify(card)
    }
    function isRemoval(oldKeys, newKeys) {
        if (newKeys.length === 0 || newKeys.length >= oldKeys.length)
            return false
        let at = 0
        for (let i = 0; i < oldKeys.length && at < newKeys.length; i++)
            if (oldKeys[i] === newKeys[at]) at++
        return at === newKeys.length
    }
    function syncCards() {
        const next = rail.cards || []
        const nextKeys = next.map(rail.cardKey)
        if (rail.isRemoval(rail.shownKeys, nextKeys)) {
            const keep = {}
            nextKeys.forEach(function (key) { keep[key] = true })
            for (let i = rail.shownKeys.length - 1; i >= 0; i--)
                if (!keep[rail.shownKeys[i]])
                    railItems.remove(i)
            rail.shownKeys = nextKeys
            return
        }
        railItems.clear()
        for (let i = 0; i < next.length; i++)
            railItems.append({ modelData: next[i] })
        rail.shownKeys = nextKeys
        // A fresh rail starts from the front.
        railScroll.stop()
        railList.contentX = railList.startX
        railList.currentIndex = rail.padActive && railList.count > 0 ? 0 : -1
    }
    onCardsChanged: rail.syncCards()
    Component.onCompleted: rail.syncCards()

    // Folded down to its title by the chevron beside it. Open to begin with;
    // the page binds it to the saved setting. A click on the title only asks
    // for the change, so the page can save it.
    property bool expanded: true
    signal toggleRequested()
    // 0 folded, 1 open; eases between, so the rails under it slide rather
    // than jump.
    property real openness: rail.expanded ? 1 : 0
    Behavior on openness { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }

    readonly property string iconFont:
        Qt.fontFamilies().indexOf("Segoe Fluent Icons") >= 0
            ? "Segoe Fluent Icons" : "Segoe MDL2 Assets"

    height: rail.titleHeight
            + (railList.y + railList.height - rail.titleHeight) * rail.openness
    // Only while folding or folded, so an open rail's covers can still pop
    // past its edges.
    clip: rail.openness < 1
    // An empty rail closes up, so the one under it moves into its place.
    visible: railList.count > 0

    // The title and its chevron, one click target. Above the list, whose
    // pop room tucks under the title and would otherwise take the click.
    Item {
        id: railHeader
        readonly property bool hovered: railHeaderArea.containsMouse && rail.mouseInControl
        x: railList.leftMargin
        z: 1
        width: railHeaderRow.implicitWidth
        height: rail.titleHeight

        Row {
            id: railHeaderRow
            height: parent.height
            spacing: 8

            Text {
                id: railTitle
                height: rail.titleHeight
                verticalAlignment: Text.AlignVCenter
                text: rail.title
                color: railHeader.hovered ? Theme.textMuted : Theme.textFaint
                font.pixelSize: 11; font.bold: true; font.letterSpacing: 2
                Behavior on color { ColorAnimation { duration: 150 } }
            }

            // Points right when folded, turns down when open.
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: String.fromCharCode(0xE76C)   // chevron right
                font.family: rail.iconFont
                font.pixelSize: 9
                color: railTitle.color
                rotation: 90 * rail.openness
            }
        }

        MouseArea {
            id: railHeaderArea
            // A little past the text, so the small title is easy to hit.
            anchors { fill: parent; margins: -6 }
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: rail.toggleRequested()
        }
    }

    ListView {
        id: railList

        // The scroll range, margins included.
        readonly property real startX: railList.originX - railList.leftMargin
        readonly property real endX:
            Math.max(railList.startX, railList.originX + railList.contentWidth
                                      + railList.rightMargin - railList.width)
        readonly property bool canBack: railList.contentX > railList.startX + 1
        readonly property bool canForward: railList.contentX < railList.endX - 1

        // The pop room above the covers tucks under the title.
        y: railTitle.height + 8 - rail.popRoom
        width: rail.width
        opacity: rail.openness
        visible: rail.openness > 0
        height: rail.cardHeight + 2 * rail.popRoom
        orientation: ListView.Horizontal
        spacing: 20
        leftMargin: rail.popRoom + 16
        rightMargin: rail.popRoom + 16
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: railItems
        currentIndex: -1
        delegate: rail.card

        // A card leaving: it rises and fades, then the cards after it slide
        // over to close the gap. It rises by the pop room and no further: the
        // list clips there, and a higher rise had its top cut off.
        remove: Transition {
            ParallelAnimation {
                NumberAnimation { property: "opacity"; to: 0; duration: 300; easing.type: Easing.OutCubic }
                NumberAnimation { property: "y"; to: -rail.popRoom; duration: 300; easing.type: Easing.OutCubic }
            }
        }
        removeDisplaced: Transition {
            SequentialAnimation {
                PauseAnimation { duration: 180 }
                NumberAnimation { property: "x"; duration: 340; easing.type: Easing.OutCubic }
            }
        }

        // VortexScrollBar is vertical-only.
        ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AsNeeded }

        // The edge arrows: a page of cards at a time, keeping the last card
        // of the old page in view so the jump is easy to follow.
        function scrollPage(step) {
            const shown = railList.width - railList.leftMargin - railList.rightMargin
            const cards = Math.max(1, Math.floor(shown / rail.pitch) - 1)
            const target = railList.contentX + step * cards * rail.pitch
            railScroll.stop()
            railScroll.to = Math.max(railList.startX, Math.min(railList.endX, target))
            railScroll.start()
        }

        NumberAnimation {
            id: railScroll
            target: railList
            property: "contentX"
            duration: 350
            easing.type: Easing.OutCubic
        }

        // No wheel handling: the vertical wheel passes through to the page,
        // which scrolls the rails as a whole. The rail itself moves sideways
        // by the edge arrows, a drag, a touchpad's sideways swipe or the pad.

    }

    // Over the rail's ends, centred on the covers. Each shows only while there
    // is more of the rail its way, and only for the mouse -- the pad already
    // walks the rail card by card.
    Repeater {
        model: [-1, 1]
        delegate: Rectangle {
            id: railArrow
            required property int modelData
            readonly property bool active: rail.mouseInControl && rail.expanded
                && (railArrow.modelData < 0 ? railList.canBack : railList.canForward)
            readonly property bool hovered: railArrowArea.containsMouse

            x: railArrow.modelData < 0 ? 8 : rail.width - width - 8
            y: railList.y + rail.popRoom + rail.coverHeight / 2 - height / 2
            // A slim tab rather than a round button, so it hides less of the
            // cover it sits over.
            width: 30; height: 84; radius: 8
            color: railArrow.hovered ? Theme.bgEmphasis : Theme.overlayButton
            border.color: railArrow.hovered ? Theme.focusRing : Theme.borderControl
            opacity: railArrow.active ? 1 : 0
            enabled: railArrow.active
            Behavior on opacity { NumberAnimation { duration: 150 } }

            // Double chevrons, white on transparent so they read against the
            // dark tab. The assets are 512x512; decoded at twice the drawn
            // size, as the review thumbs are.
            Image {
                anchors.centerIn: parent
                width: 18; height: 18
                source: railArrow.modelData < 0 ? "assets/arrow_left.png"
                                                : "assets/arrow_right.png"
                sourceSize.width: 36
                sourceSize.height: 36
                fillMode: Image.PreserveAspectFit
                smooth: true
            }
            MouseArea {
                id: railArrowArea
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: railList.scrollPage(railArrow.modelData)
            }
        }
    }
}
