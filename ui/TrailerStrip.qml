pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Shapes
import Vortex

// Trailers: a row of thumbnails with a play badge, each over its name. Clicking one emits
// picked(index); the page opens TrailerLightbox on it through DetailsMedia.
Column {
    id: strip

    property var trailers: []
    // Hover only lights a card while the mouse, not the pad, is in control.
    property bool mouseInControl: true
    // The card the controller is on, or -1. Only drawn while the pad is in
    // control; the page owns the index and steps it with left and right.
    property int focusedIndex: -1
    readonly property int count: trailerList.count

    signal picked(int index)

    onFocusedIndexChanged: {
        if (strip.focusedIndex >= 0 && strip.focusedIndex < trailerList.count)
            trailerList.positionViewAtIndex(strip.focusedIndex, ListView.Contain)
    }

    spacing: 12 - trailerList.popRoom

    ClassicDetailsSectionTitle { text: trailerList.count === 1 ? "Trailer" : "Trailers" }

    ListView {
        id: trailerList
        // Room on every side for the ring around a card.
        readonly property int popRoom: 10
        x: -popRoom
        width: strip.width + 2 * popRoom
        height: 180 + 28 + 2 * popRoom
        leftMargin: popRoom
        rightMargin: popRoom
        orientation: ListView.Horizontal
        spacing: 16
        clip: true
        model: strip.trailers
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AsNeeded }

        delegate: Item {
            id: trailerCard
            required property var modelData
            required property int index
            readonly property bool hovered: (trailerArea.containsMouse && strip.mouseInControl)
                                            || (trailerCard.index === strip.focusedIndex && !strip.mouseInControl)

            width: 320; height: trailerList.height
            z: trailerCard.hovered ? 1 : 0

            Rectangle {
                y: trailerList.popRoom
                width: 320; height: 180; radius: 8
                color: ClassicTheme.bgRaised
                clip: true
                // See RoundedCorners.qml.
                layer.enabled: true
                layer.smooth: true
                layer.effect: RoundedCorners { radius: 8 }

                // Steam's thumbnails are 293x165 and YouTube's hqdefault a
                // 480x360 letterbox whose bars the crop takes off exactly.
                Image {
                    anchors.fill: parent
                    asynchronous: true
                    fillMode: Image.PreserveAspectCrop
                    source: trailerCard.modelData.thumb
                    opacity: status === Image.Ready ? 1.0 : 0.0
                    Behavior on opacity { NumberAnimation { duration: 300; easing.type: Easing.OutCubic } }
                }

                // Play badge.
                Rectangle {
                    anchors.centerIn: parent
                    width: 56; height: 56; radius: 28
                    color: Qt.alpha(ClassicTheme.bgPanel, 0.82)

                    Shape {
                        anchors.centerIn: parent
                        anchors.horizontalCenterOffset: 2
                        width: 18; height: 20
                        preferredRendererType: Shape.CurveRenderer
                        ShapePath {
                            strokeWidth: 0
                            strokeColor: "transparent"
                            fillColor: ClassicTheme.textPrimary
                            startX: 0; startY: 0
                            PathLine { x: 18; y: 10 }
                            PathLine { x: 0; y: 20 }
                            PathLine { x: 0; y: 0 }
                        }
                    }
                }

                MouseArea {
                    id: trailerArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: strip.picked(trailerCard.index)
                }
            }

            Text {
                y: trailerList.popRoom + 180 + 8
                width: 320
                text: trailerCard.modelData.name || ""
                textFormat: Text.PlainText
                color: trailerCard.hovered ? ClassicTheme.textPrimary : ClassicTheme.textOnArt
                font.pixelSize: 15
                elide: Text.ElideRight
            }

            CardRing { shown: trailerCard.hovered }
        }
    }

    // White, just outside the picture, so nothing of it is covered.
    component CardRing: Rectangle {
        property bool shown: false
        x: -3; y: trailerList.popRoom - 3
        width: 326; height: 186
        radius: 11
        visible: shown
        color: "transparent"
        border.width: 3
        border.color: ClassicTheme.focusRing
    }
}
