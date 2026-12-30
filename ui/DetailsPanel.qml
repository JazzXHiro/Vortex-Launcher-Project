import QtQuick
import Vortex

// One of the boxes down the side of a details page: Details, Emulator, Game
// path. What is declared inside goes under its title.
Rectangle {
    id: panel

    property string title
    // The pad's stop, already gated on the pad being in control.
    property bool padFocused: false
    default property alias panelData: inner.data

    implicitHeight: inner.implicitHeight + 48
    radius: 12
    color: Theme.bgPanel
    border.width: panel.padFocused ? 3 : 0
    border.color: Theme.focusRing

    Column {
        id: inner
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 24 }
        spacing: 14
        DetailsSectionTitle { text: panel.title }
    }
}
