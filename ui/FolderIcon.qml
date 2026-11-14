import QtQuick
import QtQuick.Shapes
import Vortex

// The open-folder icon on the "Open in Explorer" buttons. Traced from the
// 512x512 folder artwork and drawn as paths, so it takes whatever colour the
// button hands it on hover -- the Segoe glyph it replaced looked different
// from Windows 10 to 11, and a PNG could not be tinted.
Item {
    id: folder
    property color color: Theme.textPrimary
    property real size: 16

    width: folder.size; height: folder.size

    Shape {
        id: shape
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer

        // The back of the folder: an outline with the tab, open at the right
        // where the front panel tucks in. Paths are in the 512x512 viewBox.
        ShapePath {
            scale: Qt.size(shape.width / 512, shape.height / 512)
            fillColor: "transparent"
            strokeColor: folder.color
            // The path's scale does not reach the stroke, so it is scaled here.
            strokeWidth: 42 * shape.width / 512
            capStyle: ShapePath.FlatCap
            joinStyle: ShapePath.RoundJoin
            PathSvg {
                path: "M404,170 V166 A39,39 0 0 0 365,127 H234 L169,85 H79 C56,85 42,100 42,124 V387 A39,39 0 0 0 81,426 H110"
            }
        }

        // The front panel, leaning to the right.
        ShapePath {
            scale: Qt.size(shape.width / 512, shape.height / 512)
            strokeWidth: -1
            fillColor: folder.color
            PathSvg {
                path: "M180,192 H445 C472,192 490,212 484,240 L452,400 C445,432 426,447 400,447 H81 V405 H89 L124,232 C130,206 152,192 180,192 Z"
            }
        }
    }
}
