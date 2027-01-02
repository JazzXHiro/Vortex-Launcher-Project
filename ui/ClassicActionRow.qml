import QtQuick

// The action row of the previous game page. What is declared inside runs from
// the left and wraps when the page is narrow; `trailing` sits at the far right
// of the last line, or on a line of its own when there is no room for it.
Item {
    id: row

    default property alias leading: flow.data
    property alias trailing: ending.data
    property int spacing: 12
    readonly property int lineHeight: 52

    implicitHeight: ending.shown ? Math.max(flow.implicitHeight, ending.y + ending.height)
                                 : flow.implicitHeight

    Flow {
        id: flow
        width: row.width
        spacing: row.spacing
    }

    // Always the last thing in the flow, so where it lands is where the
    // trailing buttons could start.
    Item {
        id: marker
        visible: ending.shown
        width: 1; height: row.lineHeight
    }
    Component.onCompleted: marker.parent = flow

    Row {
        id: ending
        // Asked of the buttons, not of the width: with none of them showing, a
        // row changed while the page was closed keeps the width it had.
        readonly property bool shown: {
            let any = false
            for (const button of ending.children)
                any = button.visible || any
            return any
        }
        readonly property bool fits: marker.x + ending.width <= row.width
        x: Math.max(0, row.width - ending.width)
        y: marker.y + (ending.fits ? 0 : row.lineHeight + row.spacing)
        spacing: 4
    }
}
