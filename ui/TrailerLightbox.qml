pragma ComponentBehavior: Bound
import QtQuick
import Vortex

// A trailer playing over the whole page, with arrows and its name. Shown
// while media.currentTrailer is set; the page places it last so it covers
// everything, and fills it to the page.
//
// The player lives in the Loader, so it exists only while this shows: closing
// it, or the page, destroys the player and frees its decoder or Chromium
// renderer.
Rectangle {
    id: trailerBox

    required property DetailsMedia media
    property var api: vortexApi
    // The page itself is showing. A closed page keeps its index for a frame
    // or so, and must not hold a player open behind it.
    property bool pageVisible: false

    visible: trailerBox.pageVisible && trailerBox.media.currentTrailer !== null
    // Full screen, the page has grown to the window (see DetailsMedia.qml)
    // and the video takes all of it, on black, without the arrows and name.
    readonly property bool fullscreen: trailerBox.media.trailerFullscreen
    color: trailerBox.fullscreen ? "black" : Theme.scrim

    // Swallows clicks on the backdrop; a click there closes.
    MouseArea {
        anchors.fill: parent
        onClicked: trailerBox.media.trailerIndex = -1
    }

    Loader {
        id: trailerLoader
        anchors.fill: parent
        anchors.margins: trailerBox.fullscreen ? 0 : 70
        active: trailerBox.visible
        sourceComponent: trailerBox.media.currentTrailer && trailerBox.media.currentTrailer.youtubeId !== ""
                         ? youtubeComponent : steamComponent
        onItemChanged: trailerBox.media.player = trailerLoader.item
    }

    Component {
        id: steamComponent
        TrailerPlayer {
            api: trailerBox.api
            source: trailerBox.media.currentTrailer ? trailerBox.media.currentTrailer.url : ""
            startMuted: !!trailerBox.api && trailerBox.api.trailersStartMuted
            fullscreen: trailerBox.fullscreen
            onFullscreenRequested: (on) => trailerBox.media.trailerFullscreen = on
        }
    }
    Component {
        id: youtubeComponent
        YouTubePlayer {
            videoId: trailerBox.media.currentTrailer ? trailerBox.media.currentTrailer.youtubeId : ""
            startMuted: !!trailerBox.api && trailerBox.api.trailersStartMuted
            fullscreen: trailerBox.fullscreen
            onFullscreenRequested: (on) => trailerBox.media.trailerFullscreen = on
        }
    }

    Text {
        anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter; bottomMargin: 26 }
        width: parent.width - 2 * 140
        visible: !trailerBox.fullscreen
        horizontalAlignment: Text.AlignHCenter
        elide: Text.ElideMiddle
        text: (trailerBox.media.currentTrailer && trailerBox.media.currentTrailer.name
               ? trailerBox.media.currentTrailer.name + "   ·   " : "")
              + (trailerBox.media.trailerIndex + 1) + " / " + trailerBox.media.trailers.length
        color: Theme.textBody
        font.pixelSize: 16
    }

    Repeater {
        model: [-1, 1]
        delegate: RoundButton {
            required property int modelData
            anchors.verticalCenter: parent.verticalCenter
            x: modelData < 0 ? 14 : trailerBox.width - width - 14
            visible: trailerBox.media.trailers.length > 1 && !trailerBox.fullscreen
            size: 44
            icon: modelData < 0 ? "left" : "right"
            label: modelData < 0 ? "Previous" : "Next"
            onClicked: trailerBox.media.stepTrailer(modelData)
        }
    }

    RoundButton {
        anchors { top: parent.top; right: parent.right; margins: 14 }
        visible: !trailerBox.fullscreen
        size: 44
        icon: "close"
        label: "Close"
        onClicked: trailerBox.media.trailerIndex = -1
    }
}
