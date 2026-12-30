import QtQuick
import Vortex

// Where a "change image" button goes: builds the button (ArtSwapButton.qml)
// only while it is on offer, as its glass is a live capture. One at work, or
// with something to say, stays up until it is done, Alt or no Alt.
Loader {
    id: spot

    property var api
    property string installDir: ""
    property string slot: "grid"       // "grid" (the card or cover), "hero" or "logo"
    property string label: ""
    property bool editing: false
    property Item backdrop
    property point backdropAt: Qt.point(spot.x, spot.y)
    property real radius: 10
    property bool mouseInControl: true
    property real noteWidth: 240

    readonly property bool containsMouse: spot.item !== null && spot.item.containsMouse
    // Up, whether for Alt or for the image it is fetching.
    readonly property bool shown: spot.active

    readonly property string swapKey: spot.installDir + "|" + spot.slot
    readonly property bool swapping: !!spot.api && spot.api.artSwapsRunning.indexOf(spot.swapKey) >= 0
    // From the start of a fetch to the end of what the button says about it.
    property bool lingering: false
    onSwapKeyChanged: spot.lingering = spot.swapping
    onSwappingChanged: {
        if (!spot.swapping) return
        lingerTimer.stop()
        spot.lingering = true
    }
    Connections {
        target: spot.api
        function onArtSwapFinished(key, changed, message) {
            if (key !== spot.swapKey) return
            spot.lingering = message !== ""
            if (spot.lingering) lingerTimer.restart()
        }
    }
    Timer {
        id: lingerTimer
        interval: 3500       // as the button's own note
        onTriggered: spot.lingering = false
    }

    width: 44; height: 44
    active: spot.installDir !== "" && (spot.editing || spot.swapping || spot.lingering)
    sourceComponent: ArtSwapButton {
        api: spot.api
        installDir: spot.installDir
        slot: spot.slot
        label: spot.label
        radius: spot.radius
        backdrop: spot.backdrop
        backdropAt: spot.backdropAt
        mouseInControl: spot.mouseInControl
        noteWidth: spot.noteWidth
    }
}
