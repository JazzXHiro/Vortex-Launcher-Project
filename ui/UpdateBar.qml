pragma ComponentBehavior: Bound
import QtQuick
import Vortex

// An update's progress: a blue bar filled as far as it has got, and a light that
// crosses the filled part, rests, and crosses again. Its colours are the light
// sweep's (LightSweep.qml); VortexUpdater.exe draws the same bar while it
// installs (draw_bar in source/updater_main.cpp).
Item {
    id: bar

    property real value: 0             // 0..1
    // Off while nothing is coming in, and with Windows' animations off.
    property bool shining: true
    property bool reducedMotion: false

    implicitHeight: 10

    Accessible.role: Accessible.ProgressBar
    Accessible.name: Math.floor(bar.value * 100) + "%"

    readonly property real clamped: Math.max(0, Math.min(1, bar.value))
    // Eased between the figures as they come in, never past the last one.
    property real shown: bar.clamped
    Behavior on shown {
        enabled: !bar.reducedMotion
        NumberAnimation { duration: 260; easing.type: Easing.OutCubic }
    }

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: Theme.bgEmphasis
    }

    Rectangle {
        id: fill
        height: parent.height
        // Never narrower than its round ends.
        width: bar.shown <= 0 ? 0 : Math.max(height, bar.width * bar.shown)
        radius: height / 2
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0.0;  color: Theme.sweepBlueDeep }
            GradientStop { position: 0.35; color: Theme.sweepBlue }
            GradientStop { position: 1.0;  color: Theme.sweepBlue }
        }

        layer.enabled: bar.lit && fill.width > fill.height
        layer.smooth: true
        layer.effect: RoundedCorners { radius: fill.radius }

        Rectangle {
            id: light
            readonly property real tail: 90
            visible: bar.lit && bar.pass > 0 && bar.pass < 1
            width: light.tail
            height: parent.height
            x: bar.pass * (fill.width + light.tail + 12) - light.tail
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0.0;  color: Qt.alpha(Theme.sweepBlueLight, 0) }
                GradientStop { position: 0.7;  color: Qt.alpha(Theme.sweepBlueLight, 0.55) }
                GradientStop { position: 0.94; color: Qt.alpha(Theme.sweepBlueTint, 0.95) }
                GradientStop { position: 1.0;  color: Theme.accent }
            }
        }
    }

    readonly property bool lit: bar.shining && !bar.reducedMotion && bar.visible

    // One crossing, as a share of whatever is filled by now.
    property real pass: 0
    SequentialAnimation on pass {
        running: bar.lit
        loops: Animation.Infinite
        NumberAnimation { from: 0; to: 1; duration: 1600; easing.type: Easing.InOutQuart }
        PauseAnimation { duration: 900 }
    }
}
