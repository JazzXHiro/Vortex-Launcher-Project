import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import Vortex

// The "Launching <game>" notice in the bottom-right corner: a translucent rounded card
// with the game's cover on the left, its name beside it, and the rolling cat
// (assets/launch_cat.png) perched on top of the card above the cover.
//
// It watches the bridge's launchingGames rather than being told about each
// launch, so every way of starting a game -- the card's PLAY, the details
// page, Browse, the pad's X -- shows it without each call site knowing.
//
// A Popup, not a plain Item, so it draws above the details pages, which are
// Popups themselves and would otherwise cover it. It is the card's size only:
// the cat hangs outside its bounds, so the empty corner above the card never
// swallows a click meant for whatever is underneath.
Popup {
    id: toast

    property var api: null

    // The game being announced, and its cover (a file:/// or https URL).
    property string gameName: ""
    property string coverSource: ""

    readonly property bool launching: !!api && api.launchingGames.indexOf(gameName) >= 0
    readonly property bool running:   !!api && api.runningGames.indexOf(gameName) >= 0

    readonly property int edgeMargin: 28
    readonly property int catSize: 88
    // How far the cat's feet sink into the card's top edge, so it sits on it
    // rather than floating just above.
    readonly property int catOverlap: 12

    // Slides the card in from the right; animated by the transitions below so
    // x itself can stay bound to the window's edge.
    property real slide: 0

    parent: Overlay.overlay
    x: parent ? parent.width - width - edgeMargin : 0
    y: parent ? parent.height - height - edgeMargin : 0
    width: 400
    height: 100
    padding: 0
    z: 10000

    modal: false
    dim: false
    focus: false
    closePolicy: Popup.NoAutoClose

    background: null

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 220; easing.type: Easing.OutCubic }
            NumberAnimation { property: "slide"; from: 80; to: 0; duration: 420; easing.type: Easing.OutBack }
        }
    }
    exit: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; to: 0; duration: 260; easing.type: Easing.InCubic }
            NumberAnimation { property: "slide"; to: 40; duration: 260; easing.type: Easing.InCubic }
        }
    }

    // Called on every new launch. A second launch while the first notice is
    // still up just swaps the contents and restarts the clock.
    function announce(name) {
        if (!name)
            return
        const details = api ? api.gameDetailsFor(name) : null
        gameName = name
        coverSource = (details && details.coverPath) ? String(details.coverPath) : ""
        minimumShown.restart()
        hardLimit.restart()
        if (!opened)
            open()
    }

    function dismiss() {
        minimumShown.stop()
        hardLimit.stop()
        lingerAfterStart.stop()
        close()
    }

    // Long enough to read, however fast the launch.
    Timer {
        id: minimumShown
        interval: 4000
        onTriggered: if (!toast.launching) toast.dismiss()
    }

    // A Steam game that never comes up keeps its launch pending for a long
    // time; the notice does not wait for it.
    Timer {
        id: hardLimit
        interval: 20000
        onTriggered: toast.dismiss()
    }

    // Once the game is actually up, "NOW PLAYING" stays a moment, then goes.
    Timer {
        id: lingerAfterStart
        interval: 2500
        onTriggered: if (!minimumShown.running) toast.dismiss()
    }

    onLaunchingChanged: {
        if (!opened || launching)
            return
        if (running)
            lingerAfterStart.restart()
        else if (!minimumShown.running)
            dismiss()
    }

    contentItem: Item {
        transform: Translate { x: toast.slide }

        // Soft shadow so the card lifts off whatever is behind it.
        MultiEffect {
            source: card
            anchors.fill: card
            shadowEnabled: true
            shadowColor: "#000000"
            shadowOpacity: 0.55
            shadowBlur: 0.9
            shadowVerticalOffset: 6
            autoPaddingEnabled: true
        }

        Rectangle {
            id: card
            anchors.fill: parent
            radius: 18
            // A dark base under the white wash keeps white text readable even
            // over a bright cover in the grid behind it; the wash is what
            // makes it read as translucent white glass.
            color: Qt.rgba(0.05, 0.05, 0.07, 0.45)

            Rectangle {
                anchors.fill: parent
                radius: parent.radius
                color: Qt.rgba(1, 1, 1, 0.2)
                border.color: Qt.rgba(1, 1, 1, 0.38)
                border.width: 1
            }

            // Cover art, a 2:3 portrait like the cards.
            Rectangle {
                id: coverFrame
                // Inset from the left edge as far as from the top and bottom.
                x: (parent.height - height) / 2
                anchors.verticalCenter: parent.verticalCenter
                height: 76
                width: Math.round(height * 2 / 3)
                radius: 8
                color: Qt.rgba(1, 1, 1, 0.12)
                border.color: Qt.rgba(1, 1, 1, 0.25)
                border.width: 1

                layer.enabled: true
                layer.smooth: true
                layer.effect: RoundedCorners { radius: coverFrame.radius }

                Image {
                    id: coverImage
                    anchors.fill: parent
                    source: toast.coverSource
                    asynchronous: true
                    cache: true
                    smooth: true
                    mipmap: true
                    sourceSize.width: width * 2
                    sourceSize.height: height * 2
                    fillMode: String(source).endsWith("/header.jpg")
                              ? Image.PreserveAspectFit : Image.PreserveAspectCrop
                }

                // No art yet: the game's initial stands in.
                Text {
                    anchors.centerIn: parent
                    visible: coverImage.status !== Image.Ready
                    text: toast.gameName ? toast.gameName.charAt(0).toUpperCase() : ""
                    color: Theme.textPrimary
                    font.pixelSize: 26
                    font.bold: true
                }
            }

            Column {
                anchors.left: coverFrame.right
                anchors.leftMargin: 18
                anchors.right: parent.right
                anchors.rightMargin: 20
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4

                Text {
                    id: statusLabel
                    text: toast.running && !toast.launching ? "NOW PLAYING" : "LAUNCHING"
                    color: Qt.rgba(1, 1, 1, 0.82)
                    font.pixelSize: 12
                    font.bold: true
                    font.letterSpacing: 2.2

                    // A slow breath while the game is still on its way.
                    SequentialAnimation on opacity {
                        running: toast.visible && toast.launching
                        loops: Animation.Infinite
                        alwaysRunToEnd: true
                        NumberAnimation { from: 1; to: 0.45; duration: 700; easing.type: Easing.InOutSine }
                        NumberAnimation { from: 0.45; to: 1; duration: 700; easing.type: Easing.InOutSine }
                    }
                }

                // Two lines at most; anything past that ends in "...".
                Text {
                    width: parent.width
                    text: toast.gameName
                    color: Theme.textPrimary
                    font.pixelSize: 19
                    font.bold: true
                    lineHeight: 1.05
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    style: Text.Raised
                    styleColor: Qt.rgba(0, 0, 0, 0.35)
                }
            }

            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: toast.dismiss()
            }
        }

        // The cat, sitting on the card's top edge above the cover. Outside the
        // popup's bounds on purpose -- see the note at the top.
        AnimatedSprite {
            id: cat
            width: toast.catSize
            height: toast.catSize
            x: coverFrame.x + coverFrame.width / 2 - width / 2
            y: -height + toast.catOverlap
            source: "assets/launch_cat.png"
            frameWidth: 200
            frameHeight: 200
            frameCount: 33
            frameRate: 50          // the animation's own rate
            loops: AnimatedSprite.Infinite
            interpolate: false
            smooth: true
            running: toast.visible
        }
    }
}
