import QtQuick
import QtQuick.Controls
import Vortex

// Shared vertical scrollbar for the launcher's scrollable views.
//
// An overlay bar with three resting widths:
//   idle      3px hairline, dim: just enough to say "this scrolls"
//   scrolling 6px, brighter, for ~0.9s after the position last moved
//   hover     8px on a faint pill track, the size worth grabbing
// A view that fits on one screen shows nothing.
//
// "Scrolling" is tracked from position changes rather than ScrollBar.active:
// WheelScroller animates contentY directly, so the Flickable never reports
// moving and active would stay false on wheel scrolls.
//
// Vertical only — the width changes come from shrinking the left padding,
// which assumes the bar runs down the right edge.
ScrollBar {
    id: control

    policy: ScrollBar.AsNeeded
    // Qt's own AsNeeded only fades its stock handle, and this one draws its own.
    visible: control.policy === ScrollBar.AlwaysOn
             || (control.policy === ScrollBar.AsNeeded && control.size < 1.0)
    minimumSize: 0.06

    property bool recentlyMoved: false
    readonly property bool grabbing: control.hovered || control.pressed
    readonly property bool awake: control.grabbing || control.recentlyMoved

    onPositionChanged: {
        control.recentlyMoved = true
        settle.restart()
    }

    Timer {
        id: settle
        interval: 900
        onTriggered: control.recentlyMoved = false
    }

    implicitWidth: 14
    // 14 - rightPadding 3 leaves 11: padding 8/5/3 gives a 3/6/8px handle.
    leftPadding: control.grabbing ? 3 : (control.awake ? 5 : 8)
    rightPadding: 3
    topPadding: 6
    bottomPadding: 6

    Behavior on leftPadding {
        NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
    }

    contentItem: Rectangle {
        implicitWidth: 6
        radius: width / 2
        color: control.pressed ? Theme.scrollHandleDown
             : control.hovered ? Theme.scrollHandleHover
             : control.awake   ? Theme.scrollHandleActive
                               : Theme.scrollHandle
        border.color: Theme.scrollHandleEdge
        border.width: 1
        Behavior on color { ColorAnimation { duration: 180 } }
    }

    background: Rectangle {
        radius: width / 2
        color: Theme.scrollTrack
        opacity: control.grabbing ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: 180 } }
    }
}
