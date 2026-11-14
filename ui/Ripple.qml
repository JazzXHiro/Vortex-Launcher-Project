import QtQuick

// A busy indicator: two rings that grow out from the centre and fade, half a
// cycle apart. Drawn after loading-ui's Ripple (a 44-unit SVG): each ring's
// radius runs 1 → 20 and its opacity 1 → 0 over 1.8 s on cubic-bezier
// curves, with a stroke of 2 units. Everything scales with the item's size.
//
// Animates only while visible, so a hidden indicator costs nothing.
Item {
    id: ripple

    property color color: "white"
    // One cycle, in ms.
    property int duration: 1800

    implicitWidth: 44
    implicitHeight: 44

    // The SVG's 44-unit box mapped onto this item.
    readonly property real unit: Math.min(width, height) / 44

    // 0 → 1 across one cycle; each ring reads its own eased progress from it.
    property real phase: 0
    NumberAnimation on phase {
        from: 0; to: 1
        duration: ripple.duration
        loops: Animation.Infinite
        running: ripple.visible
    }

    // CSS-style cubic-bezier(x1, y1, x2, y2) at time t: solves x(s) = t for
    // the curve parameter s by Newton steps, then returns y(s).
    function bezier(x1, y1, x2, y2, t) {
        const cx = 3 * x1, bx = 3 * (x2 - x1) - cx, ax = 1 - cx - bx
        const cy = 3 * y1, by = 3 * (y2 - y1) - cy, ay = 1 - cy - by
        let s = t
        for (let i = 0; i < 6; ++i) {
            const x = ((ax * s + bx) * s + cx) * s - t
            const dx = (3 * ax * s + 2 * bx) * s + cx
            if (Math.abs(x) < 1e-5 || Math.abs(dx) < 1e-6) break
            s -= x / dx
        }
        s = Math.max(0, Math.min(1, s))
        return ((ay * s + by) * s + cy) * s
    }

    component Ring: Rectangle {
        // This ring's place in the cycle, 0 → 1.
        required property real progress
        readonly property real r: 1 + 19 * ripple.bezier(0.165, 0.84, 0.44, 1, progress)

        anchors.centerIn: parent
        width: 2 * r * ripple.unit
        height: width
        radius: width / 2
        color: "transparent"
        border.width: 2 * ripple.unit
        border.color: ripple.color
        opacity: 1 - ripple.bezier(0.3, 0.61, 0.355, 1, progress)
        antialiasing: true
    }

    Ring { progress: ripple.phase }
    Ring { progress: (ripple.phase + 0.5) % 1 }
}
