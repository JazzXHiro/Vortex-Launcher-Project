import QtQuick
import Vortex

// The line above a row of covers: its title, which folds the row away, and the
// two arrows that move it.
Item {
    id: header

    property string title
    property bool expanded: true
    property bool mouseInControl: true
    // Whether there is anything to scroll, and which way there still is.
    property bool arrows: false
    property bool canBack: false
    property bool canForward: false

    signal foldRequested()
    signal scrollRequested(int step)

    implicitHeight: 44

    Item {
        id: fold
        width: Math.min(titleRow.implicitWidth, header.width - (header.arrows ? 100 : 0))
        height: parent.height
        Accessible.role: Accessible.Button
        Accessible.name: header.title + (header.expanded ? ", fold" : ", unfold")
        Accessible.onPressAction: header.foldRequested()

        HoverFill { shown: foldArea.containsMouse && header.mouseInControl }
        Row {
            id: titleRow
            anchors.verticalCenter: parent.verticalCenter
            spacing: 10
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: header.title
                color: Theme.textPrimary
                font.pixelSize: 21; font.weight: Font.Bold; font.letterSpacing: -0.4
            }
            // Points right when folded, turns down when open.
            LineIcon {
                anchors.verticalCenter: parent.verticalCenter
                name: "down"
                size: 16
                weight: 3
                rotation: header.expanded ? 0 : -90
                Behavior on rotation { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
            }
        }
        MouseArea {
            id: foldArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: header.foldRequested()
        }
    }

    Row {
        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
        visible: header.arrows
        spacing: 4
        RoundButton {
            icon: "left"; label: "Scroll left"; size: 44; quiet: true
            enabled: header.canBack
            mouseInControl: header.mouseInControl
            onClicked: header.scrollRequested(-1)
        }
        RoundButton {
            icon: "right"; label: "Scroll right"; size: 44; quiet: true
            enabled: header.canForward
            mouseInControl: header.mouseInControl
            onClicked: header.scrollRequested(1)
        }
    }
}
