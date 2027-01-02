import QtQuick
import QtQuick.Shapes

// The launcher's line icons, one set drawn in a 24x24 box with round ends, so
// they share a weight and take whatever colour the text beside them has.
Item {
    id: icon

    // One of the names in `paths`.
    property string name: ""
    property color color: Theme.textPrimary
    property real size: 20
    property real weight: 2.4
    // Filled in rather than outlined: the heart, when it is set.
    property bool filled: false

    readonly property var paths: ({
        "menu": "M3 6.5 H21 M3 12 H21 M3 17.5 H21",
        "close": "M5 5 L19 19 M19 5 L5 19",
        "search": "M18 11 A7 7 0 1 1 4 11 A7 7 0 1 1 18 11 M16.5 16.5 L21 21",
        "down": "M5 9 L12 16 L19 9",
        "left": "M15 5 L8 12 L15 19",
        "right": "M9 5 L16 12 L9 19",
        "filter": "M4 6 H20 M7 12 H17 M10 18 H14",
        "check": "M5 12 L10 17 L19 7",
        "settings": "M4 7 H13 M19 7 H20 M4 17 H5 M11 17 H20 "
                    + "M19 7 A3 3 0 1 1 13 7 A3 3 0 1 1 19 7 M11 17 A3 3 0 1 1 5 17 A3 3 0 1 1 11 17",
        "heart": "M12 20 C12 20 4 15 4 9 A4.2 4.2 0 0 1 12 7 A4.2 4.2 0 0 1 20 9 C20 15 12 20 12 20 Z",
        "pen": "M4 20 L5 16 L16 5 L19 8 L8 19 Z",
        "folder": "M3 6 H9 L11 8 H21 V19 H3 Z",
        "star": "M12 3 L14.8 9 L21 9.8 L16.4 14.2 L17.6 20.6 L12 17.4 L6.4 20.6 L7.6 14.2 L3 9.8 L9.2 9 Z",
        "plus": "M12 5 V19 M5 12 H19",
        "pause": "M8 5 V19 M16 5 V19",
        "download": "M12 4 V15 M7 10.5 L12 15.5 L17 10.5 M5 20 H19",
        "alert": "M12 5 V13.5 M12 18.5 V18.6",
        "refresh": "M20 11 A8 8 0 0 0 5.7 7 L3 9.5 M3 4 V9.5 H8.5 M4 13 A8 8 0 0 0 18.3 17 L21 14.5 M21 20 V14.5 H15.5"
    })

    width: icon.size; height: icon.size

    Shape {
        id: shape
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            scale: Qt.size(shape.width / 24, shape.height / 24)
            fillColor: icon.filled ? icon.color : "transparent"
            strokeColor: icon.color
            // The path's scale does not reach the stroke, so it is scaled here.
            strokeWidth: icon.weight * shape.width / 24
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathSvg { path: icon.paths[icon.name] || "" }
        }
    }
}
