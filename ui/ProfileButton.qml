import QtQuick
import Vortex

// A labelled button of the profile page's windows: AdjustPicture.qml's Reset,
// Cancel and Save.
Rectangle {
    id: button

    property string label
    property bool primary: false
    signal clicked()

    implicitWidth: text.implicitWidth + (button.primary ? 64 : 48)
    implicitHeight: 48
    radius: 4
    color: button.primary ? (area.containsMouse ? Theme.bgPressed : Theme.accent)
                          : (area.containsMouse ? Theme.bgEmphasis : Theme.bgRaised)
    border.width: button.primary ? 0 : 1
    border.color: Theme.borderStrong
    Behavior on color { ColorAnimation { duration: 150 } }

    Text {
        id: text
        anchors.centerIn: parent
        text: button.label
        color: button.primary ? Theme.textInverse : Theme.textBody
        font.pixelSize: 20
        font.weight: button.primary ? Font.DemiBold : Font.Normal
    }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: button.clicked()
    }
}
