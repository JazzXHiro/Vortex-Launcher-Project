import QtQuick
import QtQuick.Effects
import QtQuick.Shapes
import Vortex

// The "change image" button: swaps one of a game's images -- its card, hero or
// logo -- for another from SteamGridDB (VortexBridge::swapArt()). A rounded
// square of white glass over the art, shown only in edit mode.
//
// Build it in a Loader that is active only while it shows: the glass is a
// live capture and a blur, too much for every card in a grid.
Item {
    id: button

    property var api
    property string installDir: ""
    // Which image: "grid" (the card), "hero" or "logo".
    property string slot: "grid"
    // What it changes, in words: shown under the pointer and read out.
    property string label: ""

    // What the glass blurs, and where this button's top left corner lies on
    // it. Not an item the button is inside of, which would draw itself.
    property Item backdrop
    property point backdropAt: Qt.point(button.x, button.y)

    property real radius: 10
    property bool mouseInControl: true
    // The widest the notice under the button may be.
    property real noteWidth: 240

    readonly property bool containsMouse: area.containsMouse
    readonly property bool hovered: area.containsMouse && button.mouseInControl

    readonly property string swapKey: button.installDir + "|" + button.slot
    // Read off the bridge, so a button made while its image is being fetched
    // shows that too.
    readonly property bool busy:
        !!button.api && button.api.artSwapsRunning.indexOf(button.swapKey) >= 0

    property string note: ""

    Accessible.role: Accessible.Button
    Accessible.name: button.label
    Accessible.onPressAction: button.swap()

    function swap() {
        if (button.busy || !button.api) return
        button.note = ""
        button.api.swapArt(button.installDir, button.slot)
    }

    width: 44; height: 44
    scale: button.hovered && !button.busy ? 1.1 : 1.0
    Behavior on scale { NumberAnimation { duration: 150; easing.type: Easing.OutQuart } }
    NumberAnimation on opacity { from: 0; to: 1; duration: 150 }

    Connections {
        target: button.api
        function onArtSwapFinished(key, changed, message) {
            if (key !== button.swapKey) return
            button.note = message
            if (message !== "") noteTimer.restart()
        }
    }
    Timer {
        id: noteTimer
        interval: 3500
        onTriggered: button.note = ""
    }

    // ── The glass ───────────────────────────────────────────────────────────
    // As the Favorites heart in main.qml: a blur's edge pixels sample past
    // what they blur, so the capture reaches a blur radius further out and is
    // cut back to the button's shape.
    Item {
        id: glass
        readonly property real pad: blur.blurMax
        anchors.fill: parent
        layer.enabled: true
        layer.effect: MultiEffect {
            maskEnabled: true
            maskSource: shape
            maskThresholdMin: 0.5
            maskSpreadAtMin: 1.0
        }

        ShaderEffectSource {
            id: capture
            x: -glass.pad; y: -glass.pad
            width: glass.width + 2 * glass.pad
            height: glass.height + 2 * glass.pad
            visible: false
            sourceItem: button.backdrop
            sourceRect: Qt.rect(button.backdropAt.x - glass.pad, button.backdropAt.y - glass.pad,
                                capture.width, capture.height)
        }
        MultiEffect {
            id: blur
            anchors.fill: capture
            source: capture
            autoPaddingEnabled: false
            blurEnabled: true
            blur: 0.8
            blurMax: 16
            // The white icon has to read on white art too: 3:1 at the least,
            // hovered or not.
            brightness: -0.52
        }
        Rectangle {
            anchors.fill: parent
            color: Qt.rgba(1, 1, 1, button.hovered ? 0.2 : 0.14)
            Behavior on color { ColorAnimation { duration: 150 } }
        }
    }
    Item {
        id: shape
        anchors.fill: parent
        visible: false
        layer.enabled: true
        Rectangle {
            anchors.fill: parent
            radius: button.radius
        }
    }
    Rectangle {
        anchors.fill: parent
        radius: button.radius
        color: "transparent"
        border.width: button.hovered ? 2 : 1
        border.color: Qt.rgba(1, 1, 1, button.hovered ? 0.9 : 0.4)
    }

    // Decoded at twice the drawn size so it stays sharp on a scaled display.
    Image {
        anchors.centerIn: parent
        width: Math.round(button.width * 0.45); height: width
        visible: !button.busy
        source: "assets/shuffle.png"
        sourceSize.width: 40
        sourceSize.height: 40
        fillMode: Image.PreserveAspectFit
        smooth: true
    }

    // Fetching: three quarters of a ring, going round.
    Shape {
        id: spinner
        anchors.centerIn: parent
        width: 22; height: 22
        visible: button.busy
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: "white"
            strokeWidth: 2.5
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            PathAngleArc {
                centerX: 11; centerY: 11
                radiusX: 9; radiusY: 9
                startAngle: 0; sweepAngle: 270
            }
        }
        RotationAnimation on rotation {
            running: button.busy
            from: 0; to: 360; duration: 800
            loops: Animation.Infinite
        }
    }

    // Takes the click while busy as well, so it never lands on the card.
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: button.busy ? Qt.BusyCursor : Qt.PointingHandCursor
        onClicked: button.swap()
    }
    HintLabel {
        visible: button.hovered && !button.busy && button.note === "" && button.label !== ""
        text: button.label
    }

    // Why the image did not change, for a few seconds.
    Rectangle {
        anchors { top: parent.bottom; right: parent.right; topMargin: 6 }
        width: noteText.width + 20
        height: noteText.height + 12
        radius: 6
        color: Theme.overlayStrong
        border.color: Theme.borderStrong
        border.width: 1
        visible: button.note !== ""
        Text {
            id: noteText
            anchors.centerIn: parent
            width: Math.min(noteMetrics.advanceWidth + 2, button.noteWidth - 20)
            text: button.note
            color: Theme.textPrimary
            font.pixelSize: 12
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
        }
        TextMetrics {
            id: noteMetrics
            font: noteText.font
            text: button.note
        }
    }
}
