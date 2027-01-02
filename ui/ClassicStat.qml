import QtQuick
import Vortex

// A number in the action row: what it is, over what it says. `content` goes in
// the value's place.
Item {
    id: stat

    property string label
    property string value: ""
    default property alias content: extra.data
    // Double-click the value to change it.
    property bool editable: false
    signal editRequested()

    implicitWidth: column.width
    implicitHeight: 52

    Column {
        id: column
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2

        Text {
            text: stat.label
            color: ClassicTheme.textOnArt
            font.pixelSize: 14
        }
        Row {
            height: 26
            spacing: extra.implicitWidth > 0 ? 6 : 0
            Text {
                anchors.verticalCenter: parent.verticalCenter
                visible: stat.value !== ""
                text: stat.value
                color: ClassicTheme.textPrimary
                font.pixelSize: 18; font.weight: Font.DemiBold
                MouseArea {
                    anchors.fill: parent
                    enabled: stat.editable
                    cursorShape: Qt.IBeamCursor
                    onDoubleClicked: stat.editRequested()
                }
            }
            Row {
                id: extra
                // Never hidden for being empty: what is inside could then not
                // show itself, and it would stay empty.
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }
}
