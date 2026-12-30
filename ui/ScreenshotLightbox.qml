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
        text: "Loading…"
        color: Theme.textSecondary
        font.pixelSize: 16
    }

    Text {
        anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter; bottomMargin: 26 }
        text: (lightbox.media.lightboxIndex + 1) + " / " + lightbox.media.screenshots.length
        color: Theme.textBody
        font.pixelSize: 16
    }

    Repeater {
        model: [-1, 1]
        delegate: RoundButton {
            required property int modelData
            anchors.verticalCenter: parent.verticalCenter
            x: modelData < 0 ? 14 : lightbox.width - width - 14
            visible: lightbox.media.screenshots.length > 1
            size: 44
            icon: modelData < 0 ? "left" : "right"
            label: modelData < 0 ? "Previous" : "Next"
            onClicked: lightbox.media.stepLightbox(modelData)
        }
    }

    RoundButton {
        anchors { top: parent.top; right: parent.right; margins: 14 }
        visible: true
        size: 44
        icon: "close"
        label: "Close"
        onClicked: lightbox.media.lightboxIndex = -1
    }
}
