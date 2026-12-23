import QtQuick
import Vortex

// The ⋮ on a Browse or Discover card, opening the shared tile menu (see
// TileMenu.qml): the library card's own dots, as a component. Sits over the
// cover's art on a scrim the card draws.
Item {
    id: button

    property bool mouseInControl: true
    // The menu is open on this card: its first cell stands in for the dots,
    // so they step aside, as on a library card.
    property bool menuOpen: false

    readonly property bool hovered: area.containsMouse && button.mouseInControl
    readonly property bool containsMouse: area.containsMouse

    signal clicked()

    width: 38; height: 38
    opacity: button.menuOpen ? 0.0 : 1.0
    Behavior on opacity { NumberAnimation { duration: 150 } }

    // Drawn rather than typed, like the library card's: the ⋮ glyph renders
    // at a different weight and baseline in every font.
    Column {
        anchors.centerIn: parent
        spacing: 3
        Repeater {
            model: 3
            Rectangle {
                width: 4; height: 4; radius: 2
                color: button.hovered ? Theme.accent : Theme.bgDot
            }
        }
    }

    // Only the middle 22x26 takes the click; the item stays 38px because the
    // menu is laid over its box.
    MouseArea {
        id: area
        anchors.centerIn: parent
        width: 22; height: 26
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: button.clicked()
    }
}
