pragma ComponentBehavior: Bound
import QtQuick
import Vortex

// The strip of controller hints along the bottom of the window: what the
// buttons do on whatever is in front of the user right now. main.qml works
// out the list; this only draws it. Shown while the pad is in control and
// gone the moment the mouse takes over, like every other pad highlight.
Item {
    id: bar

    // [{ buttons: ["A"], label: "Details" }, ...]
    property var hints: []
    property bool shown: false

    implicitWidth: strip.width
    implicitHeight: strip.height
    width: implicitWidth
    height: implicitHeight

    visible: opacity > 0
    opacity: bar.shown && bar.hints.length > 0 ? 1.0 : 0.0
    Behavior on opacity { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }

    Rectangle {
        id: strip
        width: hintRow.implicitWidth + 36
        height: 40
        radius: height / 2
        color: Qt.alpha(Theme.bgPanel, 0.92)
        border.width: 1
        border.color: Theme.borderControl

        Row {
            id: hintRow
            anchors.centerIn: parent
            spacing: 26
            Repeater {
                model: bar.hints
                delegate: PadHint {
                    required property var modelData
                    anchors.verticalCenter: parent ? parent.verticalCenter : undefined
                    buttons: modelData.buttons
                    label: modelData.label
                    size: 24
                }
            }
        }
    }
}
