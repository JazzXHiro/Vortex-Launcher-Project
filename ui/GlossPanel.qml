pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Shapes
import QtQuick.Effects
import Vortex

// A brushed-silver card with a glossy top, the details page's About and
// Details sit in one each. The same recipe as a review card (halo, gloss,
// rim light, hover sheen), with metal in place of the green or red backlight.
// Children go into the padded body; give the first one width: parent.width.
Rectangle {
    id: panel

    default property alias content: body.data
    property int padding: 24
    // The section heading, drawn in a tab cut into the top-left corner: a
    // line runs out from the left edge under it, then sweeps up to meet the
    // top edge. Empty for no heading.
    property string title: ""

    readonly property bool hovered: panelHover.hovered
    // The controller has this panel selected on the details page. Lights it
    // the way a hover does, plus the focus ring the pad's selection always
    // wears, so it reads as the thing A acts on.
    property bool padFocused: false
    readonly property bool lit: panel.hovered || panel.padFocused
    // Where the hover sheen's band sits, as a fraction of the width; parked
    // off the left edge between sweeps.
    property real sheen: -0.4

    // What the panel takes up around its content, heading and padding.
    readonly property real frameHeight: body.y + panel.padding

    implicitHeight: panel.frameHeight + body.height
    radius: 14
    color: ClassicTheme.silverLow
    border.width: panel.padFocused ? 3 : 1
    border.color: panel.padFocused ? ClassicTheme.focusRing
                : (panel.hovered ? ClassicTheme.silverEdgeHover : ClassicTheme.silverEdge)
    Behavior on border.color { ColorAnimation { duration: 220 } }

    // The sheen sweeps on the first hover only. The details pages are
    // long-lived popups, so each calls rearmSheen() as it opens to give the
    // next visit its one sweep.
    property bool sheenSpent: false
    function rearmSheen() {
        sheenSweep.stop()
        panel.sheen = -0.4
        panel.sheenSpent = false
    }

    // The pad arriving gets the same one sweep a first hover would.
    onPadFocusedChanged: {
        if (panel.padFocused && !panel.sheenSpent) {
            panel.sheenSpent = true
            sheenSweep.restart()
        }
    }

    HoverHandler {
        id: panelHover
        onHoveredChanged: {
            if (hovered && !panel.sheenSpent) {
                panel.sheenSpent = true
                sheenSweep.restart()
            }
        }
    }

    NumberAnimation {
        id: sheenSweep
        target: panel; property: "sheen"
        from: -0.4; to: 1.4; duration: 1100; easing.type: Easing.InOutQuad
    }

    // Halo: stepped rings under the panel standing in for a blurred shadow,
    // brighter while the cursor is on it.
    Item {
        z: -1
        anchors.fill: parent
        opacity: panel.lit ? 1.0 : 0.4
        Behavior on opacity { NumberAnimation { duration: 220 } }
        Repeater {
            model: [ { m: 3, a: 0.10 }, { m: 6, a: 0.05 }, { m: 10, a: 0.025 } ]
            delegate: Rectangle {
                required property var modelData
                anchors.fill: parent
                anchors.margins: -modelData.m
                radius: panel.radius + modelData.m
                color: Qt.alpha(ClassicTheme.silverHalo, modelData.a)
            }
        }
    }

    // Inset by the border so the edge stays crisp, and rounded to the
    // panel's radius so nothing spills past the corners.
    Shape {
        anchors.fill: parent
        anchors.margins: 1
        preferredRendererType: Shape.CurveRenderer

        // Brushed metal: light, dark, light again across the diagonal.
        ShapePath {
            strokeWidth: -1
            fillGradient: LinearGradient {
                x1: 0; y1: 0
                x2: panel.width; y2: panel.height
                GradientStop { position: 0.0;  color: ClassicTheme.silverHi }
                GradientStop { position: 0.3;  color: ClassicTheme.silverMid }
                GradientStop { position: 0.58; color: ClassicTheme.silverLow }
                GradientStop { position: 0.85; color: ClassicTheme.silverRise }
                GradientStop { position: 1.0;  color: ClassicTheme.silverMid }
            }
            PathRectangle {
                x: 0; y: 0
                width: panel.width - 2; height: panel.height - 2
                radius: panel.radius - 1
            }
        }

        // Glossy reflection: a bright wash over the top that breaks off at a
        // soft horizon. Capped in height so a tall panel keeps it at the top.
        ShapePath {
            strokeWidth: -1
            fillGradient: LinearGradient {
                x1: 0; y1: 0
                x2: panel.width * 0.08; y2: Math.min(panel.height, 180)
                GradientStop { position: 0.0;  color: Qt.alpha(ClassicTheme.gloss, 0.11) }
                GradientStop { position: 0.44; color: Qt.alpha(ClassicTheme.gloss, 0.04) }
                GradientStop { position: 0.5;  color: Qt.alpha(ClassicTheme.gloss, 0.015) }
                GradientStop { position: 1.0;  color: Qt.alpha(ClassicTheme.gloss, 0.0) }
            }
            PathRectangle {
                x: 0; y: 0
                width: panel.width - 2; height: panel.height - 2
                radius: panel.radius - 1
            }
        }

        // Hover sheen: a diagonal band of light that sweeps across once each
        // time the pointer arrives.
        ShapePath {
            strokeWidth: -1
            fillGradient: LinearGradient {
                x1: panel.sheen * panel.width - 140; y1: 0
                x2: panel.sheen * panel.width + 140; y2: 180
                GradientStop { position: 0.0; color: Qt.alpha(ClassicTheme.gloss, 0.0) }
                GradientStop { position: 0.5; color: Qt.alpha(ClassicTheme.gloss, 0.12) }
                GradientStop { position: 1.0; color: Qt.alpha(ClassicTheme.gloss, 0.0) }
            }
            PathRectangle {
                x: 0; y: 0
                width: panel.width - 2; height: panel.height - 2
                radius: panel.radius - 1
            }
        }
    }

    // Rim light along the top edge, fading out before the corners.
    Rectangle {
        x: panel.radius; y: 1
        width: panel.width - 2 * panel.radius; height: 1
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0.0; color: Qt.alpha(ClassicTheme.gloss, 0.0) }
            GradientStop { position: 0.5; color: Qt.alpha(ClassicTheme.gloss, 0.5) }
            GradientStop { position: 1.0; color: Qt.alpha(ClassicTheme.gloss, 0.0) }
        }
    }

    // The heading's tab, cut into the top-left corner. One edge bounds it: a
    // line under the heading that sweeps up in an S and lands on the top
    // edge. Everything below (the shade, the shadow, the line) is drawn from
    // this one description of that edge.
    QtObject {
        id: tab

        readonly property bool shown: panel.title !== ""
        // The underline's height, on a whole pixel so it stays crisp.
        readonly property real lineY: Math.round(titleText.y + titleText.height + 8)
        // Where the underline lets go and starts to climb, and where the
        // climb lands on the top edge.
        readonly property real riseX: Math.round(titleText.x + titleText.contentWidth + 10)
        readonly property real landX: riseX + lineY * 1.0
        // The middle of the outline, which the line thins down to meet.
        readonly property real topY: 0.5
        // How far each end's handle reaches toward the other. Past half way
        // they cross over, which steepens the middle of the S.
        readonly property real pull: (landX - riseX) * 0.58

        // The line's weight under the heading, and the outline's weight it
        // thins to on the way up, so it melts into the top edge instead of
        // butting against it. It leaves the left edge at full weight: thinned
        // there too, the underline reads as tilted.
        readonly property real bold: 2.5
        readonly property real fine: 1.0

        // A point on the climb, t from 0 (leaving the underline) to 1 (landed).
        function climb(t) {
            const u = 1 - t
            const a = u * u * u, b = 3 * u * u * t, c = 3 * u * t * t, d = t * t * t
            return Qt.point(a * riseX + b * (riseX + pull) + c * (landX - pull) + d * landX,
                            a * lineY + b * lineY + c * topY + d * topY)
        }

        // The line as a filled ribbon rather than a stroke, because a stroke
        // cannot change weight along its length: walk the centre line, and
        // step half the local weight out to either side.
        readonly property string ribbon: {
            const centre = [ [0, lineY, bold], [riseX, lineY, bold] ]
            const steps = 36
            for (let i = 1; i <= steps; ++i) {
                const t = i / steps
                const p = climb(t)
                // Holds its weight through the bend, then thins on the way up.
                const k = Math.max(0, (t - 0.25) / 0.75)
                const ease = k * k * (3 - 2 * k)
                centre.push([p.x, p.y, bold + (fine - bold) * ease])
            }
            const over = [], under = []
            for (let i = 0; i < centre.length; ++i) {
                const before = centre[Math.max(0, i - 1)]
                const after = centre[Math.min(centre.length - 1, i + 1)]
                const dx = after[0] - before[0], dy = after[1] - before[1]
                const length = Math.sqrt(dx * dx + dy * dy) || 1
                const half = centre[i][2] / 2
                const nx = dy / length * half, ny = -dx / length * half
                const x = centre[i][0], y = centre[i][1]
                // Hundredths of a pixel is plenty, and keeps the string short.
                over.push(Math.round((x + nx) * 100) / 100 + " " + Math.round((y + ny) * 100) / 100)
                under.push(Math.round((x - nx) * 100) / 100 + " " + Math.round((y - ny) * 100) / 100)
            }
            return "M " + over.join(" L ") + " L " + under.reverse().join(" L ") + " Z"
        }
    }

    // The tab's shade, darker than the metal around it so the heading reads
    // as its own cell. Inset by the outline, like the metal.
    Shape {
        visible: tab.shown
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeWidth: -1
            fillGradient: LinearGradient {
                x1: 0; y1: 0
                x2: tab.riseX; y2: tab.lineY
                GradientStop { position: 0.0; color: Qt.alpha(ClassicTheme.silverTabShade, 0.70) }
                GradientStop { position: 1.0; color: Qt.alpha(ClassicTheme.silverTabShade, 0.42) }
            }
            startX: 1; startY: tab.lineY
            PathLine { x: 1; y: panel.radius }
            PathArc {
                x: panel.radius; y: 1
                radiusX: panel.radius - 1; radiusY: panel.radius - 1
            }
            // Along the top to where the line lands, then back down the S.
            PathLine { x: tab.landX; y: 1 }
            PathCubic {
                control1X: tab.landX - tab.pull; control1Y: 1
                control2X: tab.riseX + tab.pull; control2Y: tab.lineY
                x: tab.riseX; y: tab.lineY
            }
            PathLine { x: 1; y: tab.lineY }
        }
    }

    ClassicDetailsSectionTitle {
        id: titleText
        visible: tab.shown
        x: panel.padding; y: panel.padding - 6
        text: panel.title
        color: ClassicTheme.onSilverTitle
        // Smaller than the page's other section titles, and spaced: it is
        // cut into the metal rather than set over it.
        font.pixelSize: 16; font.letterSpacing: 2.5
    }

    // The line's shadow: its path, nudged down and right and blurred, so it
    // falls outside the tab and the heading looks raised off the metal.
    // Clipped just inside the outline, so it reaches the left edge without
    // darkening it.
    Item {
        visible: tab.shown
        anchors.fill: parent
        anchors.margins: 1
        clip: true

        Item {
            id: shadowLayer
            // Room around the strokes for the blur to spread into, and for
            // them to start out past the panel's left edge before the clip.
            readonly property real pad: 20
            readonly property real dx: 1.5
            readonly property real dy: 3

            // Only as big as the tab's corner, to keep the blurred texture small.
            x: -1 - pad; y: -1 - pad
            width: tab.landX + 2 * pad + 20
            height: tab.lineY + 2 * pad + 20

            layer.enabled: true
            layer.effect: MultiEffect {
                blurEnabled: true
                blur: 0.45
                blurMax: 12
            }

            Repeater {
                model: [ { w: 8, a: 0.22 }, { w: 4, a: 0.38 } ]
                delegate: Shape {
                    id: shadowStroke
                    required property var modelData
                    // Back in the panel's coordinates, like the line itself.
                    x: shadowLayer.pad; y: shadowLayer.pad
                    width: panel.width; height: panel.height
                    preferredRendererType: Shape.CurveRenderer

                    ShapePath {
                        strokeColor: Qt.alpha(ClassicTheme.silverTabShadow, shadowStroke.modelData.a)
                        strokeWidth: shadowStroke.modelData.w
                        fillColor: "transparent"
                        capStyle: ShapePath.FlatCap
                        joinStyle: ShapePath.RoundJoin
                        startX: -shadowLayer.pad
                        startY: tab.lineY + shadowLayer.dy
                        PathLine {
                            x: tab.riseX + shadowLayer.dx
                            y: tab.lineY + shadowLayer.dy
                        }
                        // Up the S with the line, but carried out past the
                        // top edge: it leaves the panel there, so it thins
                        // out with the line instead of trailing along the top.
                        PathCubic {
                            control1X: tab.riseX + tab.pull + shadowLayer.dx
                            control1Y: tab.lineY + shadowLayer.dy
                            control2X: tab.landX - tab.pull + shadowLayer.dx
                            control2Y: -shadowStroke.modelData.w
                            x: tab.landX + shadowLayer.dx
                            y: -shadowStroke.modelData.w
                        }
                    }
                }
            }
        }
    }

    // The line itself. It fades from its own silver under the heading to the
    // outline's colour by the time it lands, so the join cannot be seen.
    Shape {
        visible: tab.shown
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeWidth: -1
            fillGradient: LinearGradient {
                x1: 0; y1: tab.lineY * 0.6
                x2: 0; y2: 0
                GradientStop {
                    position: 0.0
                    color: panel.lit ? ClassicTheme.silverEdgeHover : ClassicTheme.silverTabLine
                }
                GradientStop { position: 1.0; color: panel.border.color }
            }
            PathSvg { path: tab.ribbon }
        }
    }

    Item {
        id: body
        x: panel.padding
        y: tab.shown ? tab.lineY + 16 : panel.padding
        width: panel.width - 2 * panel.padding
        height: childrenRect.height
    }
}
