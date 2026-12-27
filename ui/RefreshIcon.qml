import QtQuick
import QtQuick.Shapes
import Vortex

// Two arrows chasing each other round, on the button that asks the stores for
// the owned lists again. Traced from the 400x400 refresh artwork and drawn as
// paths, so it takes whatever colour the button hands it on hover.
Item {
    id: refresh
    property color color: Theme.textPrimary
    property real size: 20

    width: refresh.size; height: refresh.size

    Shape {
        id: shape
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer

        // In the arrows' own 208x208 box: each an arc and its corner head.
        ShapePath {
            scale: Qt.size(shape.width / 208, shape.height / 208)
            fillColor: "transparent"
            strokeColor: refresh.color
            // The path's scale does not reach the stroke, so it is scaled here.
            strokeWidth: 24.8 * shape.width / 208
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathSvg {
                path: "M32.8,54.6 A89.1,89.1 0 0 1 174,48.5 M185.2,12.4 V62.2 H135.3 "
                    + "M172.4,161 A87.6,87.6 0 0 1 38.9,160.2 M22.7,195.6 V145.8 H72.5"
            }
        }
    }
}
