pragma ComponentBehavior: Bound
import QtQuick
import Vortex

// A screenshot full size over the whole page, with arrows and an "i / n"
// counter. Shown while media.lightboxIndex is set; the page places it last so
// it covers everything, and fills it to the page.
Rectangle {
    id: lightbox

    required property DetailsMedia media

    visible: lightbox.media.lightboxIndex >= 0
    color: Theme.scrim
    radius: 20

    // Swallows clicks on the backdrop; a click there closes.
    MouseArea {
        anchors.fill: parent
        onClicked: lightbox.media.lightboxIndex = -1
    }

    Image {
        id: lightboxImage
        anchors.fill: parent
        anchors.margins: 70
        asynchronous: true
        fillMode: Image.PreserveAspectFit
        source: lightbox.visible && lightbox.media.screenshots[lightbox.media.lightboxIndex]
                ? lightbox.media.screenshots[lightbox.media.lightboxIndex].full : ""
        opacity: status === Image.Ready ? 1.0 : 0.0
        Behavior on opacity { NumberAnimation { duration: 300; easing.type: Easing.OutCubic } }
    }

    Text {
        anchors.centerIn: parent
        visible: lightboxImage.status === Image.Loading
        text: "LOADING…"
        color: Theme.textGhost
        font.pixelSize: 14; font.bold: true; font.letterSpacing: 2
    }

    Text {
        anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter; bottomMargin: 26 }
        text: (lightbox.media.lightboxIndex + 1) + " / " + lightbox.media.screenshots.length
        color: Theme.textMuted
        font.pixelSize: 13
    }

    Repeater {
        model: [-1, 1]
        delegate: Rectangle {
            id: arrow
            required property int modelData
            readonly property bool hovered: arrowArea.containsMouse

            anchors.verticalCenter: parent.verticalCenter
            x: arrow.modelData < 0 ? 16 : lightbox.width - width - 16
            width: 46; height: 46; radius: 23
            visible: lightbox.media.screenshots.length > 1
            color: arrow.hovered ? Theme.bgEmphasis : Theme.overlayButton
            border.color: arrow.hovered ? Theme.focusRing : Theme.borderControl

            // Same white double chevrons as the new-releases rail, decoded at
            // twice the drawn size.
            Image {
                anchors.centerIn: parent
                width: 20; height: 20
                source: arrow.modelData < 0 ? "assets/arrow_left.png"
                                            : "assets/arrow_right.png"
                sourceSize.width: 40
                sourceSize.height: 40
                fillMode: Image.PreserveAspectFit
                smooth: true
            }
            MouseArea {
                id: arrowArea
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: lightbox.media.stepLightbox(arrow.modelData)
            }
        }
    }
}
