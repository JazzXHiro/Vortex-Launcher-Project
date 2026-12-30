import QtQuick
import Vortex

// The grey laid behind words that do something while the pointer is on them.
// Goes inside the item it marks, reaching a little past its edges.
Rectangle {
    id: fill
    property bool shown: false
    property real reachX: 10
    property real reachY: 0

    z: -1
    anchors { fill: parent; leftMargin: -fill.reachX; rightMargin: -fill.reachX
              topMargin: -fill.reachY; bottomMargin: -fill.reachY }
    radius: Theme.hoverRadius
    color: Theme.hoverFill
    opacity: fill.shown ? 1 : 0
    visible: opacity > 0
    Behavior on opacity { NumberAnimation { duration: 100 } }
}
