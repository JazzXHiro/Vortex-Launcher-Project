pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Vortex

// SCREENSHOTS: a row of IGDB thumbnails. Clicking one emits picked(index);
// the page opens ScreenshotLightbox on it through DetailsMedia.
Column {
    id: strip

    property var screenshots: []
    // Hover only lights a card while the mouse, not the pad, is in control.
    property bool mouseInControl: true
    // The card the controller is on, or -1. Only drawn while the pad is in
    // control; the page owns the index and steps it with left and right.
    property int focusedIndex: -1
    readonly property int count: shotList.count

    signal picked(int index)

    onFocusedIndexChanged: {
        if (strip.focusedIndex >= 0 && strip.focusedIndex < shotList.count)
            shotList.positionViewAtIndex(strip.focusedIndex, ListView.Contain)
    }

    spacing: 14

    ClassicDetailsSectionTitle { text: "SCREENSHOTS" }

    ListView {
        id: shotList
        // Padded out past the column on every side so a hovered thumbnail can
        // grow without being clipped, while the first one still lines up
        // with the title.
        readonly property int popRoom: 10
        x: -popRoom
        width: strip.width + 2 * popRoom
        height: 180 + 2 * popRoom
        leftMargin: popRoom
        rightMargin: popRoom
        orientation: ListView.Horizontal
        spacing: 14
        clip: true
        model: strip.screenshots
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AsNeeded }

        delegate: Item {
            id: shot
            required property var modelData
            required property int index
            readonly property bool hovered: (shotArea.containsMouse && strip.mouseInControl)
                                            || (shot.index === strip.focusedIndex && !strip.mouseInControl)

            width: 320; height: shotList.height
            z: shot.hovered ? 1 : 0

            Rectangle {
                anchors.centerIn: parent
                width: 320; height: 180; radius: 10
                color: ClassicTheme.bgRaised
                clip: true
                // See RoundedCorners.qml, and TrailerStrip's trailerRing for
                // why the ring is its own child.
                layer.enabled: true
                layer.smooth: true
                layer.effect: RoundedCorners { radius: 10 }

                scale: shot.hovered ? 1.05 : 1.0
                Behavior on scale { NumberAnimation { duration: 200; easing.type: Easing.OutQuart } }

                Image {
                    anchors.fill: parent
                    anchors.margins: 2
                    asynchronous: true
                    fillMode: Image.PreserveAspectCrop
                    // IGDB's screenshot_med is a fixed 569x320, so the cap is
                    // known without reading it: the card's size, never past
                    // the original, since Qt would otherwise upscale it on a
                    // 2x screen.
                    sourceSize.width: Math.min(width, 569 / Screen.devicePixelRatio)
                    sourceSize.height: Math.min(height, 320 / Screen.devicePixelRatio)
                    source: shot.modelData.thumb
                    opacity: status === Image.Ready ? 1.0 : 0.0
                    Behavior on opacity { NumberAnimation { duration: 300; easing.type: Easing.OutCubic } }
                }
                Rectangle {
                    anchors.fill: parent
                    radius: parent.radius
                    color: "transparent"
                    border.width: 2
                    border.color: shot.hovered ? ClassicTheme.focusRing : ClassicTheme.borderMuted
                }

                MouseArea {
                    id: shotArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: strip.picked(shot.index)
                }
            }
        }
    }
}
