import QtQuick
import Vortex

// One line of a silver panel's list: its name, then what it says. `content`
// replaces or follows the words; `tools` sits at the right end.
Item {
    id: info

    property string label
    property string value: ""
    property color valueColor: ClassicTheme.onSilverText
    // The hairline over it; the first of a list goes without.
    property bool ruled: true
    default property alias content: extra.data
    property alias tools: ending.data

    // Room for Your game's short names; Details, with longer ones, asks for more.
    property int labelWidth: 84
    readonly property real valueX: info.labelWidth + 16

    width: parent ? parent.width : 0
    implicitHeight: Math.max(words.visible ? words.implicitHeight : 0,
                             extra.implicitHeight, 22) + 18
                    + (words.visible && extra.implicitHeight > 0 ? words.implicitHeight + 8 : 0)

    Text {
        y: 9
        width: info.labelWidth
        text: info.label
        color: ClassicTheme.onSilverLabel
        font.pixelSize: 15
        lineHeightMode: Text.FixedHeight; lineHeight: 22
        wrapMode: Text.WordWrap
    }
    Text {
        id: words
        x: info.valueX; y: 9
        width: info.width - x - (ending.implicitWidth > 0 ? ending.implicitWidth + 16 : 0)
        visible: info.value !== ""
        // A long path breaks before a folder's name, never after its drive.
        text: info.value.replace(/^([A-Za-z]:)(?=[\\/])/, "$1\u2060")
        textFormat: Text.PlainText
        color: info.valueColor
        font.pixelSize: 15
        lineHeightMode: Text.FixedHeight; lineHeight: 22
        // A path has no spaces to break at.
        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
    }
    Column {
        id: extra
        x: info.valueX
        y: 9 + (words.visible ? words.implicitHeight + 8 : 0)
        width: info.width - x
        spacing: 12
    }
    Row {
        id: ending
        anchors.right: parent.right
        y: 5
    }
    Rectangle {
        visible: info.ruled
        anchors { left: parent.left; right: parent.right; top: parent.top }
        height: 1
        color: ClassicTheme.onSilverRule
    }
}
