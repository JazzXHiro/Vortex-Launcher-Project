import QtQuick
import Vortex

// The action row's numbers, kept together: when the page is too narrow for
// them they wrap as one, and at the start of a line they lose the rule that
// sets them apart from the buttons and line up with what is above.
Item {
    id: stats

    default property alias content: row.data
    // The rule and the room around it, ahead of the first number.
    readonly property int lead: 28
    // The width never changes with this, or the two could chase each other.
    readonly property bool startsLine: stats.x === 0

    implicitWidth: stats.lead + row.width
    implicitHeight: 52

    Rectangle {
        x: 8
        anchors.verticalCenter: parent.verticalCenter
        visible: !stats.startsLine
        width: 1; height: 44
        color: ClassicTheme.divider
    }
    Row {
        id: row
        x: stats.startsLine ? 0 : stats.lead
        spacing: 24
    }
}
