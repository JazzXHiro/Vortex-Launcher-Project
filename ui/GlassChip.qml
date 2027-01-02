import QtQuick
import QtQuick.Shapes
import Vortex

// A genre pill on the details pages: a pane of smoked glass, lit from above,
// sat on a thin ledge that shows below its lower edge so the pill reads as
// raised off the page. Kept plain on purpose: at this size a reflection or a
// glint drawn inside the face reads as a scratch, so the light is carried by
// the face's fade and one highlight along its top edge.
Item {
    id: chip

    property string label
    // How far the ledge shows below the face.
    property int rise: 2

    // What lies under the glass: enough dark for the words to hold on bright
    // art, or a colour for a pill that says something about the game.
    property color tint: Qt.alpha(ClassicTheme.bgPanel, 0.4)

    readonly property int faceHeight: 30
    readonly property real r: faceHeight / 2

    implicitWidth: Math.ceil(chipText.implicitWidth) + 30
    implicitHeight: faceHeight + rise

    // The ledge: only the sliver between the face's lower edge and the same
    // edge dropped by `rise`, so it never shows through the translucent face.
    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            fillColor: ClassicTheme.glassChipLedge
            strokeWidth: -1

            startX: 0; startY: chip.r
            PathLine { x: 0; y: chip.r + chip.rise }
            PathArc {
                x: chip.r; y: chip.faceHeight + chip.rise
                radiusX: chip.r; radiusY: chip.r
                direction: PathArc.Counterclockwise
            }
            PathLine { x: chip.width - chip.r; y: chip.faceHeight + chip.rise }
            PathArc {
                x: chip.width; y: chip.r + chip.rise
                radiusX: chip.r; radiusY: chip.r
                direction: PathArc.Counterclockwise
            }
            PathLine { x: chip.width; y: chip.r }
            PathArc {
                x: chip.width - chip.r; y: chip.faceHeight
                radiusX: chip.r; radiusY: chip.r
            }
            PathLine { x: chip.r; y: chip.faceHeight }
            PathArc {
                x: 0; y: chip.r
                radiusX: chip.r; radiusY: chip.r
            }
        }
    }

    Rectangle {
        width: chip.width
        height: chip.faceHeight
        radius: chip.r
        color: chip.tint
    }

    // The face: fog that thins toward the bottom.
    Rectangle {
        id: face
        width: chip.width
        height: chip.faceHeight
        radius: chip.r
        border.width: 1
        border.color: ClassicTheme.glassChipRim
        gradient: Gradient {
            GradientStop { position: 0.0; color: ClassicTheme.glassChipTop }
            GradientStop { position: 1.0; color: ClassicTheme.glassChipBottom }
        }

        // The light catching the top edge, fading out before the round ends.
        Rectangle {
            x: chip.r; y: 1
            width: parent.width - chip.faceHeight; height: 1
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0.0; color: Qt.alpha(ClassicTheme.gloss, 0.0) }
                GradientStop { position: 0.5; color: Qt.alpha(ClassicTheme.gloss, 0.55) }
                GradientStop { position: 1.0; color: Qt.alpha(ClassicTheme.gloss, 0.0) }
            }
        }

        Text {
            id: chipText
            anchors.centerIn: parent
            text: chip.label
            color: ClassicTheme.textPrimary
            font.pixelSize: 14
            font.weight: Font.DemiBold
            font.letterSpacing: 0.2
        }
    }
}
