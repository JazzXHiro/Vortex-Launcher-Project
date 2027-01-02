import QtQuick
import Vortex

// Words that do something: "Read the storyline", "Read more". The words line up
// with the text above them; the ground that lights up under the pointer reaches
// past them.
Item {
    id: link
    property string text
    signal clicked()

    implicitWidth: words.implicitWidth
    implicitHeight: 32

    Accessible.role: Accessible.Button
    Accessible.name: link.text
    Accessible.onPressAction: link.clicked()

    Rectangle {
        anchors { fill: parent; leftMargin: -12; rightMargin: -12; topMargin: -4; bottomMargin: -4 }
        radius: 8
        color: Qt.alpha(ClassicTheme.gloss, area.containsMouse ? 0.1 : 0)
        Behavior on color { ColorAnimation { duration: 150 } }
        MouseArea {
            id: area
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: link.clicked()
        }
    }
    Text {
        id: words
        anchors.verticalCenter: parent.verticalCenter
        text: link.text
        color: area.containsMouse ? ClassicTheme.onSilverLinkHover : ClassicTheme.onSilverLink
        font.pixelSize: 15; font.weight: Font.DemiBold
    }
}
