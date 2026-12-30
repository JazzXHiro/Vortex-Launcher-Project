pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Effects
import Vortex

// The details pages' sticky title strip: the game's banner, unblurred, tinted
// with the panel, so the strip reads as a slice of the hero above rather than
// a flat bar. Fills its parent
// and keeps to its shape -- rounded at every corner -- so it can be laid
// straight over the strip's own fill, which shows until the art arrives.
Item {
    id: glass

    // The art to frost; empty while the page is closed, so nothing is held.
    property string source: ""
    // Matches the strip's own corners.
    property real radius: 20
    // How much of the panel colour is laid over the blurred art. Enough to
    // keep the title legible on a bright banner, little enough that the art's
    // colour still comes through.
    property real tint: 0.3
    property color tintColor: Theme.bgBar

    anchors.fill: parent

    // Shown sharp, so decoded at the strip's own width rather than below it,
    // or the art would read soft once stretched across a wide window.
    Image {
        id: art
        anchors.fill: parent
        visible: false
        source: glass.source
        sourceSize.width: Math.max(960, Math.ceil(glass.width * Screen.devicePixelRatio))
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        cache: true
    }

    // The strip's shape: rounded at every corner.
    Item {
        id: shape
        anchors.fill: parent
        visible: false
        layer.enabled: true

        Rectangle {
            anchors.fill: parent
            radius: glass.radius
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
            saturation: 0.15
            autoPaddingEnabled: false
            maskEnabled: true
            maskSource: shape
            // Maps the mask's alpha straight through, so the corners keep
            // their antialiasing (see FrostedHero.qml).
            maskThresholdMin: 0.5
            maskSpreadAtMin: 1.0
        }

        // The panel tint over it, in the same shape.
        Rectangle {
            anchors.fill: parent
            radius: glass.radius
            color: Qt.alpha(glass.tintColor, glass.tint)
        }
    }
}
