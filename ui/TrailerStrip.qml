pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Shapes
import Vortex

// TRAILERS: a row of thumbnails with a play badge. Clicking one emits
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

    spacing: 14

    ClassicDetailsSectionTitle { text: "TRAILERS" }

    ListView {
        id: trailerList
        // Same padding as the screenshot row, for the same hover growth.
        readonly property int popRoom: 10
        x: -popRoom
        width: strip.width + 2 * popRoom
        height: 180 + 2 * popRoom
        leftMargin: popRoom
        rightMargin: popRoom
        orientation: ListView.Horizontal
        spacing: 14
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
                anchors.centerIn: parent
                width: 320; height: 180; radius: 10
                color: ClassicTheme.bgRaised
                clip: true
                // See RoundedCorners.qml. The ring is drawn last, by
                // trailerRing, since a Rectangle's own border sits under its
                // children and the thumbnail's corners would cover its curve.
                layer.enabled: true
                layer.smooth: true
                layer.effect: RoundedCorners { radius: 10 }

                scale: trailerCard.hovered ? 1.05 : 1.0
                Behavior on scale { NumberAnimation { duration: 200; easing.type: Easing.OutQuart } }

                // Steam's thumbnails are 293x165 and YouTube's hqdefault a
                // 480x360 letterbox whose bars the crop takes off exactly.
                Image {
                    anchors.fill: parent
                    anchors.margins: 2
                    asynchronous: true
                    fillMode: Image.PreserveAspectCrop
                    source: trailerCard.modelData.thumb
                    opacity: status === Image.Ready ? 1.0 : 0.0
                    Behavior on opacity { NumberAnimation { duration: 300; easing.type: Easing.OutCubic } }
                }

                // The name, over a fade so it reads on any frame.
                Rectangle {
                    anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 2 }
                    height: 54
                    visible: trailerCard.modelData.name !== ""
                    gradient: Gradient {
                        GradientStop { position: 0.0; color: "transparent" }
                        GradientStop { position: 1.0; color: ClassicTheme.overlayStrong }
                    }
                    Text {
                        anchors { left: parent.left; right: parent.right; bottom: parent.bottom
                                  leftMargin: 12; rightMargin: 12; bottomMargin: 9 }
                        text: trailerCard.modelData.name
                        color: ClassicTheme.textPrimary
                        font.pixelSize: 12; font.bold: true
                        elide: Text.ElideRight
                    }
                }

                // Play badge.
                Rectangle {
                    anchors.centerIn: parent
                    width: 56; height: 56; radius: 28
                    color: trailerCard.hovered ? ClassicTheme.bgEmphasis : ClassicTheme.overlayButton
                    border.width: 2
                    border.color: trailerCard.hovered ? ClassicTheme.focusRing : ClassicTheme.borderControl
                    Behavior on color { ColorAnimation { duration: 150 } }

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

                Rectangle {
                    id: trailerRing
                    anchors.fill: parent
                    radius: parent.radius
                    color: "transparent"
                    border.width: 2
                    border.color: trailerCard.hovered ? ClassicTheme.focusRing : ClassicTheme.borderMuted
                }

                MouseArea {
                    id: trailerArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: strip.picked(trailerCard.index)
                }
            }
        }
    }
}
