import QtQuick
import QtQuick.Controls
import Vortex

// A bare icon that lights up under the pointer: the pens beside the title and
// the play time.
Item {
    id: button

    property string icon
    property string tip
    property bool mouseInControl: true
    // Off, it goes but its room stays, so what follows it holds still.
    property bool available: true
    signal triggered()

    readonly property bool hovered: area.containsMouse && button.mouseInControl

    implicitWidth: 44; implicitHeight: 44
    opacity: button.available ? 1.0 : 0.0
    enabled: button.available

    Accessible.role: Accessible.Button
    Accessible.ignored: !button.available
    Accessible.name: button.tip
    Accessible.onPressAction: button.triggered()

    Rectangle {
        anchors.fill: parent
        radius: 8
        color: Qt.alpha(ClassicTheme.gloss, button.hovered ? 0.14 : 0)
        Behavior on color { ColorAnimation { duration: 150 } }
    }
    LineIcon {
        anchors.centerIn: parent
        name: button.icon
        size: 18
        weight: 2.2
        color: button.hovered ? ClassicTheme.textPrimary : ClassicTheme.textOnArt
    }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: button.triggered()
    }
    ToolTip.visible: button.hovered
    ToolTip.delay: 400
    ToolTip.text: button.tip
}
