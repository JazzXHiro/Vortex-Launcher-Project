pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Vortex

// "Sort by name" in the top bar, and the list under it. What it is set to is
// LibraryFilter.qml's.
Item {
    id: sort

    required property var filter
    property bool mouseInControl: true
    readonly property bool open: list.visible
    function close() { list.close() }

    readonly property string label:
        sort.filter.sortOptions.find(option => option.value === sort.filter.sortBy)?.label ?? ""

    implicitWidth: face.implicitWidth
    implicitHeight: 44

    Accessible.role: Accessible.Button
    Accessible.name: faceText.text
    Accessible.onPressAction: list.open()

    HoverFill { shown: faceArea.containsMouse && sort.mouseInControl; reachX: 12; reachY: -3 }
    Row {
        id: face
        anchors.verticalCenter: parent.verticalCenter
        spacing: 8
        Text {
            id: faceText
            anchors.verticalCenter: parent.verticalCenter
            text: sort.filter.sorted ? "Sort by " + sort.label.toLowerCase() : "Sort"
            color: Theme.textPrimary
            font.pixelSize: 16; font.weight: Font.DemiBold
        }
        LineIcon {
            anchors.verticalCenter: parent.verticalCenter
            name: "down"
            size: 14
            weight: 3
            rotation: list.visible ? 180 : 0
        }
    }
    MouseArea {
        id: faceArea
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: list.open()
    }

    component Choice: Rectangle {
        id: choice
        property string label
        property bool chosen: false
        signal pressed()

        width: parent ? parent.width : 0
        height: 42
        radius: 8
        opacity: choice.enabled ? 1 : 0.45
        color: choiceArea.containsMouse && choice.enabled ? Theme.popHover : "transparent"
        Accessible.role: Accessible.MenuItem
        Accessible.name: choice.label
        Accessible.onPressAction: choice.pressed()

        Text {
            anchors { left: parent.left; leftMargin: 12; verticalCenter: parent.verticalCenter }
            text: choice.label
            color: Theme.textPrimary
            font.pixelSize: 16; font.weight: Font.DemiBold
        }
        LineIcon {
            anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
            visible: choice.chosen
            name: "check"
            size: 17
            weight: 3
        }
        MouseArea {
            id: choiceArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: choice.pressed()
        }
    }

    Popup {
        id: list
        y: sort.height + 6
        width: 230
        padding: 8
        // Modal, so the press that closes it goes no further: one on the
        // button would open it again.
        modal: true
        dim: false
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 120 } }
        exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: 90 } }
        background: Rectangle {
            radius: 12
            color: Theme.bgPop
            border.width: 1
            border.color: Theme.popBorder
        }
        contentItem: Column {
            Repeater {
                model: sort.filter.sortOptions
                Choice {
                    required property var modelData
                    label: modelData.label
                    chosen: sort.filter.sortBy === modelData.value
                    onPressed: {
                        sort.filter.sortBy = modelData.value
                        list.close()
                    }
                }
            }
            Item {
                width: parent.width
                height: 17
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width; height: 1
                    color: Theme.borderControl
                }
            }
            // Nothing to turn round while nothing is sorted.
            Choice {
                enabled: sort.filter.sorted
                label: "Descending order"
                chosen: sort.filter.descending
                onPressed: sort.filter.descending = !sort.filter.descending
            }
        }
    }
}
