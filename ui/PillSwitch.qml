import QtQuick
import Vortex

// A labelled switch for the top bar: the whole pill turns blue when it is on.
Rectangle {
    id: pill

    property string text: ""
    property bool on: false
    property bool mouseInControl: true
    readonly property bool hovered: area.containsMouse && pill.mouseInControl

    signal toggled()

    implicitWidth: row.implicitWidth + 28
    implicitHeight: 44
    radius: height / 2
    color: pill.on ? (pill.hovered ? Qt.lighter(Theme.blue, 1.08) : Theme.blue)
                   : (pill.hovered ? Theme.pillHover : Theme.pillRest)
    Behavior on color { ColorAnimation { duration: 150 } }

    Accessible.role: Accessible.CheckBox
    Accessible.name: pill.text
    Accessible.checked: pill.on
    Accessible.onPressAction: pill.toggled()

    Row {
        id: row
        x: 20
        anchors.verticalCenter: parent.verticalCenter
        spacing: 12
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: pill.text
            color: pill.on ? Theme.inkOnBlue : Theme.textPrimary
            font.pixelSize: 16; font.weight: Font.Bold
        }
        SwitchTrack {
            anchors.verticalCenter: parent.verticalCenter
            on: pill.on
            onTrack: Theme.inkOnBlue
            onKnob: Theme.blue
        }
    }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: pill.toggled()
    }
}
