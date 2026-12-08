pragma ComponentBehavior: Bound
import QtQuick
import Vortex

// A controller hint: the button (or a chord, LB + Y) and what it does.
Row {
    id: hint

    // One name, or several pressed together: ["LB", "Y"].
    property var buttons: []
    property string label: ""
    property real size: 22
    property color labelColor: Theme.textBody
    // Between the buttons: "+" for a chord, "/" for either one.
    property string joiner: "+"

    spacing: Math.round(hint.size * 0.35)

    Row {
        anchors.verticalCenter: parent.verticalCenter
        spacing: Math.round(hint.size * 0.18)
        Repeater {
            model: hint.buttons
            delegate: Row {
                id: part
                required property string modelData
                required property int index
                anchors.verticalCenter: parent ? parent.verticalCenter : undefined
                spacing: Math.round(hint.size * 0.18)
                Text {
                    visible: part.index > 0
                    anchors.verticalCenter: parent.verticalCenter
                    text: hint.joiner
                    color: Theme.textMuted
                    font.pixelSize: Math.round(hint.size * 0.6)
                    font.bold: true
                }
                PadGlyph {
                    anchors.verticalCenter: parent.verticalCenter
                    button: part.modelData
                    size: hint.size
                }
            }
        }
    }

    Text {
        visible: hint.label !== ""
        anchors.verticalCenter: parent.verticalCenter
        text: hint.label
        color: hint.labelColor
        font.pixelSize: Math.round(hint.size * 0.58)
        font.bold: true
        font.letterSpacing: 1
    }
}
