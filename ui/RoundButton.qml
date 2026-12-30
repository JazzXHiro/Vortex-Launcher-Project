import QtQuick
import QtQuick.Controls
import Vortex

// A square button, its corners rounded, with one line icon in it: Back, Refresh,
// a rail's arrows.
Rectangle {
    id: button

    property string icon: ""
    property string label: ""          // the tooltip, and what a screen reader says
    property real size: 38
    property real iconSize: 20
    property real iconWeight: 2.4
    // Clear until hovered, for one that sits in a line of text.
    property bool quiet: false
    // How far the icon leans under the pointer: Back's, the way it goes.
    property real lean: 0
    // Spins in the icon's place while what it started is still going.
    property bool busy: false
    property bool mouseInControl: true
    readonly property bool hovered: area.containsMouse && button.mouseInControl

    signal clicked()

    implicitWidth: button.size; implicitHeight: button.size
    radius: Theme.hoverRadius
    color: !(button.hovered && button.enabled) ? (button.quiet ? "transparent" : Theme.bgControl)
         : !button.quiet ? Theme.bgEmphasis
         : area.pressed ? Theme.barPressed : Theme.barHover
    opacity: button.enabled ? 1 : 0.35
    Behavior on color { ColorAnimation { duration: 120 } }

    Accessible.role: Accessible.Button
    Accessible.name: button.label
    Accessible.onPressAction: button.clicked()

    HintLabel {
        visible: button.hovered && button.label !== ""
        text: button.label
    }

    LineIcon {
        anchors.centerIn: parent
        anchors.horizontalCenterOffset: button.hovered ? button.lean : 0
        name: button.icon
        size: button.iconSize
        weight: button.iconWeight
        opacity: button.busy ? 0 : 1
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: 120 } }
        Behavior on anchors.horizontalCenterOffset { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
    }
    Swirling {
        anchors.centerIn: parent
        width: button.size * 0.8; height: width
        opacity: button.busy ? 1 : 0
        visible: opacity > 0
        running: visible
        color: Theme.textPrimary
        strokeWidth: 64
        Behavior on opacity { NumberAnimation { duration: 160 } }
    }

    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: button.busy ? Qt.BusyCursor : Qt.PointingHandCursor
        onClicked: if (!button.busy) button.clicked()
    }
}
