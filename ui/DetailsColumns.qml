import QtQuick

// The body of a details page: what there is to read on the left, and the boxes
// (DetailsPanel.qml) down the right, under it instead where there is no room.
Item {
    id: columns

    property alias main: mainColumn.data
    property alias side: sideColumn.data
    readonly property bool sideBySide: columns.width >= 880

    implicitHeight: columns.sideBySide ? Math.max(mainColumn.implicitHeight, sideColumn.implicitHeight)
                                       : mainColumn.implicitHeight + 48 + sideColumn.implicitHeight

    Column {
        id: mainColumn
        width: columns.sideBySide ? columns.width - 320 - 48 : columns.width
        spacing: 48
    }
    Column {
        id: sideColumn
        x: columns.sideBySide ? columns.width - 320 : 0
        y: columns.sideBySide ? 0 : mainColumn.implicitHeight + 48
        width: columns.sideBySide ? 320 : columns.width
        spacing: 20
    }
}
