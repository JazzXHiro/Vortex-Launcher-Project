pragma ComponentBehavior: Bound
import QtQuick
import Vortex

// One of a few, side by side in a pill: the mood, the profile graph's period.
Rectangle {
    id: picker

    property var options: []           // { value, label }
    property var value
    property bool mouseInControl: true
    // The option the pad is on, -1 for none.
    property int focusedIndex: -1
    signal picked(var value)

    implicitWidth: row.implicitWidth + 6
    implicitHeight: 44
    radius: height / 2
    color: Theme.bgControl

    Row {
        id: row
        x: 3; y: 3
        Repeater {
            model: picker.options
            Rectangle {
                id: option
                required property var modelData
                required property int index
                readonly property bool chosen: picker.value === option.modelData.value
                readonly property bool lit: optionArea.containsMouse && picker.mouseInControl

                width: optionText.implicitWidth + 32
                height: picker.height - 6
                radius: height / 2
                color: option.chosen ? Theme.accent : option.lit ? Theme.bgEmphasis : "transparent"
                border.width: picker.focusedIndex === option.index ? 3 : 0
                border.color: option.chosen ? Theme.blue : Theme.focusRing
                Accessible.role: Accessible.RadioButton
                Accessible.name: option.modelData.label
                Accessible.checked: option.chosen
                Accessible.onPressAction: picker.picked(option.modelData.value)

                Text {
                    id: optionText
                    anchors.centerIn: parent
                    text: option.modelData.label
                    color: option.chosen ? Theme.textInverse : Theme.textPrimary
                    font.pixelSize: 15; font.weight: Font.Bold
                }
                MouseArea {
                    id: optionArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: picker.picked(option.modelData.value)
                }
            }
        }
    }
}
