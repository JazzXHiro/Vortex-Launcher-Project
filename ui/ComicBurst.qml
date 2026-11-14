pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Shapes
import Vortex

// Three comic-book "pop" strokes flicking out of a corner -- up, up-left and
// left -- for the moment something is hit. Place the item on the point they
// radiate from; it has no size of its own and draws up and to the left of it.
// play() shoots them out from the centre, then snaps them away outward, the
// inner ends chasing the outer ones so each stroke reads as thrown.
Item {
    id: burst
    property color color: Theme.textPrimary
    property real lineWidth: 3
    // How far from the point each stroke starts and how far it reaches.
    property real inner: 7
    property real outer: 23

    // Where along inner..outer each stroke's ends are: head leads, tail chases.
    property real head: 0
    property real tail: 0

    width: 0; height: 0
    visible: burstAnim.running

    function play() {
        burstAnim.stop()
        burst.head = 0; burst.tail = 0; burst.opacity = 1
        burstAnim.start()
    }

    // One stroke along `angle` (degrees, screen space, 0 = right, 90 = up).
    // Bowed a little to one side, as a hand-drawn line is.
    component Stroke: ShapePath {
        id: stroke
        property real angle
        property real reach: 1        // a shorter stroke scales its outer end
        property real bow: 1.5
        readonly property real dx: Math.cos(stroke.angle * Math.PI / 180)
        readonly property real dy: -Math.sin(stroke.angle * Math.PI / 180)
        readonly property real span: (burst.outer - burst.inner) * stroke.reach
        readonly property real r0: burst.inner + stroke.span * burst.tail
        readonly property real r1: burst.inner + stroke.span * burst.head
        readonly property real rm: (stroke.r0 + stroke.r1) / 2

        strokeColor: burst.color
        strokeWidth: burst.lineWidth
        fillColor: "transparent"
        capStyle: ShapePath.RoundCap
        startX: stroke.dx * stroke.r0
        startY: stroke.dy * stroke.r0
        PathQuad {
            x: stroke.dx * stroke.r1
            y: stroke.dy * stroke.r1
            // Pushed off the stroke's line, perpendicular to it.
            controlX: stroke.dx * stroke.rm - stroke.dy * stroke.bow
            controlY: stroke.dy * stroke.rm + stroke.dx * stroke.bow
        }
    }

    Shape {
        preferredRendererType: Shape.CurveRenderer
        Stroke { angle: 92;  reach: 0.8; bow: 0 }
        Stroke { angle: 138; bow: 2 }
        Stroke { angle: 178; bow: -1 }
    }

    SequentialAnimation {
        id: burstAnim
        // Out...
        NumberAnimation {
            target: burst; property: "head"
            to: 1; duration: 130; easing.type: Easing.OutCubic
        }
        PauseAnimation { duration: 110 }
        // ...and away.
        ParallelAnimation {
            NumberAnimation {
                target: burst; property: "tail"
                to: 1; duration: 170; easing.type: Easing.InQuad
            }
            NumberAnimation {
                target: burst; property: "opacity"
                to: 0; duration: 170; easing.type: Easing.InQuad
            }
        }
    }
}
