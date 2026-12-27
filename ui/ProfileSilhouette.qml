import QtQuick
import QtQuick.Shapes
import Vortex

// The figure standing in for a profile picture until one is chosen: a head and
// shoulders on the frame's bottom edge.
Item {
    id: figure
    clip: true

    readonly property real unit: Math.min(width, height) / 220

    Shape {
        width: 220; height: 220
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom }
        scale: figure.unit
        transformOrigin: Item.Bottom
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeWidth: -1
            fillColor: Theme.textMuted
            PathAngleArc { centerX: 110; centerY: 78; radiusX: 40; radiusY: 40; startAngle: 0; sweepAngle: 360 }
        }
        ShapePath {
            strokeWidth: -1
            fillColor: Theme.textMuted
            PathSvg { path: "M34 220 C34 160 66 130 110 130 C154 130 186 160 186 220 Z" }
        }
    }
}
