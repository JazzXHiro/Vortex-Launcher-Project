pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Effects
import Vortex

// The details pages' sticky title strip, frosted: the game's banner blurred
// right down to colour and tinted with the panel, so the strip reads as a
// translucent pane of the hero above rather than a flat bar. Fills its parent
// and keeps to its shape -- rounded top corners, square bottom -- so it can be
// laid straight over the strip's own fill, which shows until the art arrives.
Item {
    id: glass

    // The art to frost; empty while the page is closed, so nothing is held.
    property string source: ""
    // Matches the strip's own top corners.
    property real radius: 20
    // How much of the panel colour is laid over the blurred art. Enough to
    // keep the title legible on a bright banner, little enough that the art's
    // colour still comes through.
    property real tint: 0.3

    anchors.fill: parent

    // Only lightly blurred, so some detail survives -- but still decoded well
    // under full size: a 1920-wide banner at full resolution is megabytes for
    // a strip 84 px tall.
    Image {
        id: art
        anchors.fill: parent
        visible: false
        source: glass.source
        sourceSize.width: 960
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        cache: true
    }

    // The strip's shape: rounded on top, square at the foot.
    Item {
        id: shape
        anchors.fill: parent
        visible: false
        layer.enabled: true

        Rectangle {
            anchors.fill: parent
            radius: glass.radius
        }
        Rectangle {
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: glass.radius
        }
    }

    Item {
        anchors.fill: parent
        opacity: art.status === Image.Ready ? 1.0 : 0.0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: 300; easing.type: Easing.OutCubic } }

        MultiEffect {
            anchors.fill: parent
            source: art
            blurEnabled: true
            blur: 0.5
            blurMax: 32
            saturation: 0.15
            // Unpadded, so the blur clamps at the strip's edges instead of
            // fading them out to transparent.
            autoPaddingEnabled: false
            maskEnabled: true
            maskSource: shape
            // Maps the mask's alpha straight through, so the corners keep
            // their antialiasing (see FrostedHero.qml).
            maskThresholdMin: 0.5
            maskSpreadAtMin: 1.0
        }

        // The panel tint over it, in the same shape: one rounded rectangle run
        // past the foot and clipped there, so its bottom corners are cut off
        // square without a second, overlapping layer doubling the tint.
        Item {
            anchors.fill: parent
            clip: true

            Rectangle {
                width: parent.width
                height: parent.height + glass.radius
                radius: glass.radius
                color: Qt.alpha(Theme.bgPanel, glass.tint)
            }
        }
    }
}
