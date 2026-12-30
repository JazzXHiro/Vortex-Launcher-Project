import QtQuick

// FINISHED and a small switch, after PLAY TIME on both details pages. Styled
// as the stat captions beside it rather than as an action button, and with
// the same switch colours as Settings.
Item {
    id: toggle
    property bool checked: false
    // Pad focus, already gated on the pad being in control by the caller.
    property bool focused: false
    property bool mouseInControl: true
    signal toggled()

    readonly property bool lit: toggle.focused || (area.containsMouse && toggle.mouseInControl)

    implicitWidth: row.implicitWidth + 16
    implicitHeight: 34

    Rectangle {
        anchors.fill: parent
        radius: 8
        color: "transparent"
        border.width: toggle.focused ? 2 : 0
        border.color: ClassicTheme.focusRing
    }

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 10

        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: "FINISHED"
            color: toggle.checked || toggle.lit ? ClassicTheme.textSecondary : ClassicTheme.textMuted
            font.pixelSize: 12; font.bold: true; font.letterSpacing: 1
            Behavior on color { ColorAnimation { duration: 150 } }
        }

        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: 34; height: 18
            radius: height / 2
            color: toggle.checked ? ClassicTheme.switchOnBg : ClassicTheme.bgSurface
            border.width: 1
            border.color: toggle.checked ? ClassicTheme.switchOn
                        : (toggle.lit ? ClassicTheme.borderStrong : ClassicTheme.borderControl)
            Behavior on color { ColorAnimation { duration: 150 } }
            Behavior on border.color { ColorAnimation { duration: 150 } }

            Rectangle {
                width: 12; height: 12
                radius: height / 2
                anchors.verticalCenter: parent.verticalCenter
                x: toggle.checked ? parent.width - width - 3 : 3
                color: toggle.checked ? ClassicTheme.switchOn : ClassicTheme.bgSwitchHandle
                Behavior on x { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                Behavior on color { ColorAnimation { duration: 150 } }
            }
        }
    }

    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: toggle.toggled()
    }
}
