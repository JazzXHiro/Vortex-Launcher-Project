import QtQuick
import Vortex

// One of a few choices in Your game, white while it is the one in use.
Rectangle {
    id: chip

    property string label
    property bool selected: false
    property bool mouseInControl: true
    signal picked()

    width: Math.min(chipText.implicitWidth + 32, parent ? parent.width : 10000)
    height: 44
    radius: 8
    color: chip.selected ? ClassicTheme.accent
         : (chipArea.containsMouse && chip.mouseInControl ? ClassicTheme.buttonHover : ClassicTheme.button)
    border.width: 1
    border.color: chip.selected ? ClassicTheme.accent : ClassicTheme.buttonLine
    Behavior on color { ColorAnimation { duration: 150 } }

    Accessible.role: Accessible.RadioButton
    Accessible.name: chip.label
    Accessible.checked: chip.selected
    Accessible.onPressAction: chip.picked()

    Text {
        id: chipText
        anchors.centerIn: parent
        width: Math.min(implicitWidth, chip.width - 24)
        text: chip.label
        elide: Text.ElideRight
        color: chip.selected ? ClassicTheme.textInverse : ClassicTheme.textPrimary
        font.pixelSize: 15; font.weight: Font.DemiBold
    }
    MouseArea {
        id: chipArea
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: chip.picked()
    }
}
