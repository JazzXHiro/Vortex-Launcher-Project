import QtQuick
import QtQuick.Shapes
import Vortex

// The heart, wherever a favourite is shown. Drawn from heart.svg's path rather
// than typed as ♥: the glyph's shape and baseline change with whichever font
// supplies it, and a PNG could not take the colour the button asks for.
//
// Setting `active` plays the favourite animation: the outline-coloured heart
// squashes in, a bloom of activeColor swells from its centre, and the heart
// pops back out filled, overshooting a touch before it settles. Clearing it
// fades the fill back out with a small rebound. The state a heart is created
// in is shown as-is, so opening a page on a favourite does not replay it.
Item {
    id: heart
    // Colour of the unset heart, and of every heart that never sets `active`.
    property color color: Theme.textPrimary
    property color activeColor: Theme.favorite
    property bool active: false
    property real size: 18
    // The instant the filled heart pops out, for anything that wants to land
    // its own flourish on the same beat (ComicBurst on the details pages).
    signal popped()

    width: heart.size; height: heart.size

    component HeartShape: Shape {
        id: shape
        property color fill
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeWidth: -1
            fillColor: shape.fill
            // The path is in the SVG's 24x24 viewBox.
            scale: Qt.size(shape.width / 24, shape.height / 24)
            PathSvg {
                path: "M17.5,1.917a6.4,6.4,0,0,0-5.5,3.3,6.4,6.4,0,0,0-5.5-3.3A6.8,6.8,0,0,0,0,8.967c0,4.547,4.786,9.513,8.8,12.88a4.974,4.974,0,0,0,6.4,0C19.214,18.48,24,13.514,24,8.967A6.8,6.8,0,0,0,17.5,1.917Z"
            }
        }
    }

    // Scaled rather than the root, so a caller's own scale is left alone.
    Item {
        id: body
        anchors.fill: parent

        HeartShape { fill: heart.color }

        HeartShape {
            id: filled
            fill: heart.activeColor
            opacity: heart.active ? 1 : 0   // replaced on the first change
        }

        // Centred on the heart's body rather than its box, which the lobes
        // and the point leave a little high.
        Rectangle {
            id: bloom
            property real grow: 0
            x: (heart.width - width) / 2
            y: heart.height * 0.5 - height / 2
            width: heart.size * 0.92 * bloom.grow
            height: width
            radius: width / 2
            color: heart.activeColor
            opacity: 0
            antialiasing: true
        }
    }

    property bool _ready: false
    Component.onCompleted: heart._ready = true

    onActiveChanged: {
        if (!heart._ready)
            return
        fillIn.stop(); fillOut.stop()
        if (heart.active) fillIn.start(); else fillOut.start()
    }

    SequentialAnimation {
        id: fillIn
        ScriptAction { script: { filled.opacity = 0; bloom.grow = 0; bloom.opacity = 0 } }
        // The press: the empty heart squashes in.
        NumberAnimation {
            target: body; property: "scale"
            to: 0.78; duration: 140; easing.type: Easing.InOutQuad
        }
        // The bloom swells from the centre until it all but covers the heart.
        ParallelAnimation {
            NumberAnimation {
                target: bloom; property: "grow"
                from: 0.08; to: 1; duration: 150; easing.type: Easing.OutQuad
            }
            NumberAnimation {
                target: bloom; property: "opacity"
                from: 0.55; to: 0.8; duration: 150
            }
        }
        // The pop: filled, and past full size.
        ScriptAction { script: heart.popped() }
        ParallelAnimation {
            NumberAnimation {
                target: filled; property: "opacity"
                to: 1; duration: 70
            }
            NumberAnimation {
                target: bloom; property: "opacity"
                to: 0; duration: 90
            }
            NumberAnimation {
                target: body; property: "scale"
                to: 1.14; duration: 120; easing.type: Easing.OutQuad
            }
        }
        // And the settle, dipping just under before it rests.
        NumberAnimation {
            target: body; property: "scale"
            to: 0.96; duration: 120; easing.type: Easing.InOutQuad
        }
        NumberAnimation {
            target: body; property: "scale"
            to: 1.0; duration: 140; easing.type: Easing.OutQuad
        }
        ScriptAction { script: bloom.grow = 0 }
    }

    SequentialAnimation {
        id: fillOut
        ScriptAction { script: bloom.opacity = 0 }
        ParallelAnimation {
            NumberAnimation {
                target: filled; property: "opacity"
                to: 0; duration: 180; easing.type: Easing.OutQuad
            }
            SequentialAnimation {
                NumberAnimation {
                    target: body; property: "scale"
                    to: 0.85; duration: 90; easing.type: Easing.OutQuad
                }
                NumberAnimation {
                    target: body; property: "scale"
                    to: 1.0; duration: 220; easing.type: Easing.OutBack
                }
            }
        }
    }
}
