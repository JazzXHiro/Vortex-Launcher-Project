pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Vortex

// One titled, sideways-scrolling row of covers on the Browse tab, with edge
// arrows for the mouse. BrowsePage stacks two -- new releases and upcoming --
// and hands both the same card, sized by the page so the rows match.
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

    height: railList.y + railList.height
    // An empty rail closes up, so the one under it moves into its place.
    visible: railList.count > 0

    Text {
        id: railTitle
        x: railList.leftMargin
        height: rail.titleHeight
        verticalAlignment: Text.AlignVCenter
        text: rail.title
        color: Theme.textFaint
        font.pixelSize: 11; font.bold: true; font.letterSpacing: 2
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
        height: rail.cardHeight + 2 * rail.popRoom
        orientation: ListView.Horizontal
        spacing: 20
        leftMargin: rail.popRoom + 16
        rightMargin: rail.popRoom + 16
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: rail.cards
        currentIndex: -1
        delegate: rail.card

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

        // A horizontal ListView ignores the vertical wheel entirely, and that
        // is the only wheel most mice have. Turn it into sideways scrolling;
        // a touchpad's sideways swipe still reaches the list on its own.
        WheelHandler {
            orientation: Qt.Vertical
            onWheel: (event) => {
                // A touchpad reports pixels; a mouse notch (120) moves about a card.
                const delta = event.pixelDelta.y !== 0 ? event.pixelDelta.y
                                                       : event.angleDelta.y * 1.5
                if (delta === 0)
                    return
                railScroll.stop()
                railList.contentX = Math.max(railList.startX,
                                             Math.min(railList.endX, railList.contentX - delta))
            }
        }

        // A refreshed list is a new array; start from the front of it.
        onModelChanged: {
            railScroll.stop()
            railList.contentX = railList.startX
            railList.currentIndex = rail.padActive && railList.count > 0 ? 0 : -1
        }
    }

    // Over the rail's ends, centred on the covers. Each shows only while there
    // is more of the rail its way, and only for the mouse -- the pad already
    // walks the rail card by card.
    Repeater {
        model: [-1, 1]
        delegate: Rectangle {
            id: railArrow
            required property int modelData
            readonly property bool active: rail.mouseInControl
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
