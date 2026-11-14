import QtQuick
import QtQuick.Shapes

// "Swirling" spinner, ported from loading-ui.com/docs/components/swirling.
//
// The original is an 800 x 800 SVG holding one r=200 circle with a 50-unit
// round-capped stroke, driven by two CSS animations:
//
//   dash  1.5 s ease-in-out infinite alternate
//           0%   stroke-dasharray   1, 800   stroke-dashoffset     0
//           50%  stroke-dasharray 400, 400   stroke-dashoffset  -200
//           100% stroke-dasharray 800,   1   stroke-dashoffset  -800
//   spin  2 s linear infinite, a full turn about the centre
//
// The dash period (801 or 800) is shorter than the circumference (~1257), so
// the pattern repeats and up to three dashes are on the ring at once -- that
// is what makes the tail appear to split and rejoin. Rather than lean on Qt's
// dash pattern (measured in stroke widths, and drawn differently at the seam)
// each dash is drawn as its own arc, clipped to the path the way SVG does.
//
// All geometry is in the SVG's 800-unit frame, scaled to the item's size.
Item {
    id: swirl

    property bool running: true
    property color color: "black"
    // In the SVG's 800-unit frame, like the original's strokeWidth.
    property real strokeWidth: 50
    property int capStyle: ShapePath.RoundCap
    // Length of one dash sweep; the spin takes 4/3 of it, as in the CSS.
    property int duration: 1500

    implicitWidth: 24
    implicitHeight: 24

    readonly property real radius: 200
    readonly property real circumference: 2 * Math.PI * radius

    // [dash, gap, offset] at 0%, 50% and 100%. Offset is -stroke-dashoffset:
    // how far along the path the pattern has moved.
    readonly property var keys: [[1, 800, 0], [400, 400, 200], [800, 1, 800]]

    // 0..2 forward, 2..4 back again: "alternate" plays the keyframes in reverse
    // on every other cycle. CSS reverses the easing too, but ease-in-out is
    // symmetric, so mirroring the playhead is exact.
    property real t: 0
    NumberAnimation on t {
        from: 0; to: 4
        duration: swirl.duration * 2
        loops: Animation.Infinite
        running: swirl.running && swirl.visible
    }

    // CSS ease-in-out, cubic-bezier(0.42, 0, 0.58, 1).
    function ease(x) {
        const x1 = 0.42, x2 = 0.58
        let s = x
        for (let i = 0; i < 8; i++) {
            const bx = 3 * (1 - s) * (1 - s) * s * x1 + 3 * (1 - s) * s * s * x2 + s * s * s - x
            const dx = 3 * (1 - s) * (1 - s) * x1 + 6 * (1 - s) * s * (x2 - x1) + 3 * s * s * (1 - x2)
            if (Math.abs(bx) < 1e-5 || dx < 1e-6)
                break
            s = Math.max(0, Math.min(1, s - bx / dx))
        }
        return 3 * (1 - s) * s * s + s * s * s      // y1 = 0, y2 = 1
    }

    readonly property real u: t < 2 ? t : 4 - t
    readonly property int seg: Math.min(1, Math.floor(u))
    readonly property real k: ease(u - seg)
    function lerp(i) { return keys[seg][i] + (keys[seg + 1][i] - keys[seg][i]) * k }
    readonly property real dash: lerp(0)
    readonly property real gap: lerp(1)
    readonly property real offset: lerp(2)

    // Dash n of the pattern, clipped to [0, circumference]: [start, length].
    function span(n) {
        const a = offset + n * (dash + gap)
        const s = Math.max(0, a)
        const e = Math.min(circumference, a + dash)
        return [s, Math.max(0, e - s)]
    }
    readonly property var spanA: span(-1)
    readonly property var spanB: span(0)
    readonly property var spanC: span(1)

    readonly property real degPerUnit: 360 / circumference

    Item {
        id: stage
        width: 800; height: 800
        anchors.centerIn: parent
        scale: Math.min(swirl.width, swirl.height) / 800

        RotationAnimator on rotation {
            from: 0; to: 360
            duration: Math.round(swirl.duration * 4 / 3)
            loops: Animation.Infinite
            running: swirl.running && swirl.visible
        }

        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer

            // One arc per dash that can be on the ring. A clipped-away dash
            // draws nothing; a 1-unit one is a dot, as its round cap makes it
            // in the original. The SVG circle starts at 3 o'clock and runs
            // clockwise, and so does an angle arc with a positive sweep.
            ShapePath {
                strokeColor: swirl.spanA[1] > 0 ? swirl.color : "transparent"
                strokeWidth: swirl.strokeWidth
                fillColor: "transparent"
                capStyle: swirl.capStyle
                PathAngleArc {
                    centerX: 400; centerY: 400
                    radiusX: swirl.radius; radiusY: swirl.radius
                    startAngle: swirl.spanA[0] * swirl.degPerUnit
                    sweepAngle: Math.max(0.01, swirl.spanA[1] * swirl.degPerUnit)
                }
            }

            ShapePath {
                strokeColor: swirl.spanB[1] > 0 ? swirl.color : "transparent"
                strokeWidth: swirl.strokeWidth
                fillColor: "transparent"
                capStyle: swirl.capStyle
                PathAngleArc {
                    centerX: 400; centerY: 400
                    radiusX: swirl.radius; radiusY: swirl.radius
                    startAngle: swirl.spanB[0] * swirl.degPerUnit
                    sweepAngle: Math.max(0.01, swirl.spanB[1] * swirl.degPerUnit)
                }
            }

            ShapePath {
                strokeColor: swirl.spanC[1] > 0 ? swirl.color : "transparent"
                strokeWidth: swirl.strokeWidth
                fillColor: "transparent"
                capStyle: swirl.capStyle
                PathAngleArc {
                    centerX: 400; centerY: 400
                    radiusX: swirl.radius; radiusY: swirl.radius
                    startAngle: swirl.spanC[0] * swirl.degPerUnit
                    sweepAngle: Math.max(0.01, swirl.spanC[1] * swirl.degPerUnit)
                }
            }
        }
    }
}
