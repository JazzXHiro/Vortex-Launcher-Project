import QtQuick
import Vortex

// Words that do something: "Show more", "Read more".
Text {
    id: link
    signal clicked()

    color: area.containsMouse ? Theme.linkHover : Theme.link
    font.pixelSize: 16; font.weight: Font.Bold
    // Marked as if hovered: the pad is on it.
    property bool lit: false

    Accessible.role: Accessible.Button
    Accessible.name: link.text
    Accessible.onPressAction: link.clicked()

    HoverFill { shown: area.containsMouse || link.lit; reachX: 8; reachY: 4 }
    MouseArea {
        id: area
        anchors { fill: parent; margins: -6 }
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: link.clicked()
    }
}
