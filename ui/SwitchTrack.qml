import QtQuick
import Vortex

// The sliding part of a switch. What it is inside of takes the press.
Rectangle {
    id: track

    property bool on: false
    // The colours, for a switch that sits on something already lit.
    property color onTrack: Theme.switchOnBg
    property color onKnob: Theme.switchOn
    property color offTrack: Theme.bgSwitchHandle

    implicitWidth: 46; implicitHeight: 26
    radius: height / 2
    color: track.on ? track.onTrack : track.offTrack
    Behavior on color { ColorAnimation { duration: 150 } }

    Rectangle {
        width: 18; height: 18; radius: 9
        y: 4
        x: track.on ? track.width - width - 4 : 4
        color: track.on ? track.onKnob : Theme.menuBg
        Behavior on x { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
        Behavior on color { ColorAnimation { duration: 150 } }
    }
}
