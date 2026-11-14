import QtQuick
import Vortex

// An open gift box with a heart hovering over it. Setting `active` (or calling
// play()) drops the heart into the box: it lifts a touch, falls in, the box
// gives under the landing, its four flaps fold shut in two pairs, the box
// thumps down and sparkles pop out around it. Clearing `active` runs the same
// thing backwards, quicker. The state the icon is created in is shown as-is,
// so a page opening on a filled box does not replay it.
//
// Drawn in one colour, like the artwork it came from: the faces are solid and
// what separates them is a thin cut of nothing, not a darker line. That cut is
// why this is a Canvas and not a Shape -- each part erases a ring around
// itself ("destination-out") before it is filled, so whatever is in front
// always reads against what is behind it, at any colour and on any background.
// A Shape can only add paint. The box is modelled in 3D and projected
// isometrically so the flaps can swing on their hinges; the canvas redraws
// only while `progress` moves.
//
// All geometry is in a 64 x 64 frame scaled to `size`.
Item {
    id: box

    property color color: Theme.textPrimary
    property real size: 48
    property bool active: false
    // 0 = open box, heart above it; 1 = shut box with its sparkles. Driven by
    // `active` and play(), but can be set directly to hold any frame.
    property real progress: box.active ? 1 : 0   // replaced on the first change
    // Length of the full forward animation, in ms.
    property int duration: 1500
    // When false, `active` only switches between the two still frames and the
    // animation runs only through play() -- for a caller that wants it on a
    // click and not whenever the state it shows changes underneath.
    property bool animateChanges: true

    // The moment the last sparkle has landed.
    signal finished()

    width: box.size; height: box.size

    // Replays the whole thing from the open box, whatever `active` is.
    function play() {
        anim.stop()
        box.progress = 0
        anim.to = 1
        anim.duration = box.duration
        anim.start()
    }

    property bool _ready: false
    Component.onCompleted: box._ready = true

    onActiveChanged: {
        if (!box._ready)
            return
        var target = box.active ? 1 : 0
        if (!box.animateChanges) {
            // A play() already heading there is the click this change came
            // from; leave it running.
            if (!(anim.running && anim.to === target)) {
                anim.stop()
                box.progress = target
            }
            return
        }
        anim.stop()
        anim.to = target
        // Closing is the show; opening back up just gets out of the way.
        var span = box.active ? box.duration : box.duration * 0.4
        anim.duration = Math.max(1, Math.abs(anim.to - box.progress) * span)
        anim.start()
    }

    NumberAnimation {
        id: anim
        target: box; property: "progress"
        easing.type: Easing.Linear
        onFinished: if (box.progress >= 1) box.finished()
    }

    onProgressChanged: canvas.requestPaint()
    onColorChanged: canvas.requestPaint()

    Canvas {
        id: canvas
        anchors.fill: parent
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: box._paint(getContext("2d"))
    }

    // ---- Timeline, in ms of the forward animation at its 1500 ms length ----
    readonly property var _t: ({
        lift: [0, 130],          // heart rises a little before it goes
        fall: [130, 430],        // and drops in
        land: [390, 570],        // the box gives under it
        backL: [470, 760],       // first pair of flaps: back-left...
        frontR: [520, 810],      // ...and the front-right one opposite it
        backR: [720, 1010],      // second pair, on top: back-right...
        frontL: [770, 1060],     // ...and front-left
        thump: [1030, 1210],     // the shut box settles
        sparks: [[1090, 1390], [1150, 1440], [1210, 1430], [1250, 1470], [1290, 1500]]
    })

    // ---- Geometry, in the 64 x 64 frame ----
    readonly property real _k: 25          // length of a box edge
    readonly property real _h: 0.8         // box height, in edge lengths
    readonly property real _ox: 32         // where the back corner of the floor
    readonly property real _oy: 37         // projects to
    readonly property real _floor: 62      // lowest point: the front-bottom corner
    readonly property real _flap: 0.5      // flap length; each pair meets in the middle
    readonly property real _openBack: 140  // flap angles when open: 0 is shut,
    readonly property real _openFront: 198 // 180 lies flat outward

    function _seg(t, span) { return Math.max(0, Math.min(1, (t - span[0]) / (span[1] - span[0]))) }
    function _inQuad(u) { return u * u }
    function _outQuad(u) { return 1 - (1 - u) * (1 - u) }
    function _inOutCubic(u) { return u < 0.5 ? 4 * u * u * u : 1 - Math.pow(-2 * u + 2, 3) / 2 }
    function _outBack(u) {
        var c1 = 2.2, c3 = c1 + 1
        return 1 + c3 * Math.pow(u - 1, 3) + c1 * Math.pow(u - 1, 2)
    }

    // Isometric projection: x runs to the right-back, z to the left-back, y up.
    // The box fills x, z in [0, 1] and y in [0, _h].
    function _p(x, y, z) {
        return [box._ox + (x - z) * box._k * 0.8660254,
                box._oy + (x + z) * box._k * 0.5 - y * box._k]
    }

    function _poly(ctx, pts) {
        ctx.beginPath()
        ctx.moveTo(pts[0][0], pts[0][1])
        for (var i = 1; i < pts.length; ++i)
            ctx.lineTo(pts[i][0], pts[i][1])
        ctx.closePath()
    }

    // Cuts a ring of `gap` round the current path, then fills it.
    function _cutAndFill(ctx, gap, alpha) {
        ctx.globalCompositeOperation = "destination-out"
        ctx.lineWidth = gap * 2
        ctx.stroke()
        ctx.globalCompositeOperation = "source-over"
        ctx.globalAlpha = alpha === undefined ? 1 : alpha
        ctx.fill()
        ctx.globalAlpha = 1
    }

    // A flap hinged on the top edge a..b, swung `deg` from shut. `shut` is the
    // direction it lies in when closed (pointing into the box); opening turns
    // it up and over towards the outside.
    function _flapPts(a, b, shut, deg) {
        var r = deg * Math.PI / 180, c = Math.cos(r), s = Math.sin(r), L = box._flap
        var d = [shut[0] * c, s, shut[2] * c]
        return [box._p(a[0], a[1], a[2]), box._p(b[0], b[1], b[2]),
                box._p(b[0] + d[0] * L, b[1] + d[1] * L, b[2] + d[2] * L),
                box._p(a[0] + d[0] * L, a[1] + d[1] * L, a[2] + d[2] * L)]
    }

    function _heartPath(ctx, s) {
        ctx.beginPath()
        ctx.moveTo(0, 0.95 * s)
        ctx.bezierCurveTo(-0.35 * s, 0.65 * s, -1.0 * s, 0.2 * s, -1.0 * s, -0.3 * s)
        ctx.arc(-0.5 * s, -0.3 * s, 0.5 * s, Math.PI, 2 * Math.PI, false)
        ctx.arc(0.5 * s, -0.3 * s, 0.5 * s, Math.PI, 2 * Math.PI, false)
        ctx.bezierCurveTo(1.0 * s, 0.2 * s, 0.35 * s, 0.65 * s, 0, 0.95 * s)
        ctx.closePath()
    }

    // A four-armed twinkle: arms with a gap at the centre, popping in with an
    // overshoot and a quarter turn.
    function _twinkle(ctx, cx, cy, arm, u, minWidth) {
        if (u <= 0) return
        var sc = box._outBack(u)
        ctx.save()
        ctx.translate(cx, cy)
        ctx.rotate(-(1 - u) * Math.PI / 2)
        ctx.globalAlpha = Math.min(1, u * 4)
        ctx.lineCap = "round"
        ctx.lineWidth = Math.max(2.6, minWidth)
        ctx.beginPath()
        for (var i = 0; i < 4; ++i) {
            var a = i * Math.PI / 2, dx = Math.cos(a), dy = Math.sin(a)
            ctx.moveTo(dx * arm * 0.34 * sc, dy * arm * 0.34 * sc)
            ctx.lineTo(dx * arm * sc, dy * arm * sc)
        }
        ctx.stroke()
        ctx.restore()
    }

    // A small four-pointed star.
    function _spark(ctx, cx, cy, r, u) {
        if (u <= 0) return
        var sc = box._outBack(u) * r
        ctx.save()
        ctx.translate(cx, cy)
        ctx.rotate((1 - u) * Math.PI / 2)
        ctx.globalAlpha = Math.min(1, u * 4)
        ctx.beginPath()
        ctx.moveTo(0, -sc)
        ctx.quadraticCurveTo(0, 0, sc, 0)
        ctx.quadraticCurveTo(0, 0, 0, sc)
        ctx.quadraticCurveTo(0, 0, -sc, 0)
        ctx.quadraticCurveTo(0, 0, 0, -sc)
        ctx.closePath()
        ctx.fill()
        ctx.restore()
    }

    function _paint(ctx) {
        var T = box._t
        var t = box.progress * 1500
        var H = box._h
        var P = box._p

        ctx.reset()
        ctx.clearRect(0, 0, canvas.width, canvas.height)
        var scale = Math.min(canvas.width, canvas.height) / 64
        if (scale <= 0) return
        ctx.translate((canvas.width - 64 * scale) / 2, (canvas.height - 64 * scale) / 2)
        ctx.scale(scale, scale)
        // The cut between parts: never thinner than about a device pixel.
        var gap = Math.max(1.7, 1.15 / scale)

        ctx.fillStyle = box.color
        ctx.strokeStyle = box.color
        ctx.lineJoin = "round"

        // ---- Where everything is at time t ----
        var lift = box._outQuad(box._seg(t, T.lift))
        var fall = box._inQuad(box._seg(t, T.fall))
        // Hovering over the opening, then down past the front rim, out of sight.
        var heartY = 12 - 2.5 * lift + (58 - 12 + 2.5) * fall
        var heartS = 11 * (1 - 0.15 * fall)
        var heartTilt = (-7 * lift * (1 - fall)) * Math.PI / 180

        var land = Math.sin(Math.PI * box._seg(t, T.land))
        var thump = Math.sin(Math.PI * box._seg(t, T.thump))
        var squashY = 1 - 0.08 * land - 0.06 * thump
        var squashX = 1 + 0.04 * land + 0.03 * thump

        function angle(span, open) { return open * (1 - box._inOutCubic(box._seg(t, span))) }
        var flaps = [
            // hinge a, hinge b, shut direction, angle, is a back flap; in the
            // order they stack once shut
            { a: [0, H, 0], b: [0, H, 1], shut: [1, 0, 0],  deg: angle(T.backL, box._openBack),   back: true },
            { a: [1, H, 0], b: [1, H, 1], shut: [-1, 0, 0], deg: angle(T.frontR, box._openFront), back: false },
            { a: [0, H, 0], b: [1, H, 0], shut: [0, 0, 1],  deg: angle(T.backR, box._openBack),   back: true },
            { a: [0, H, 1], b: [1, H, 1], shut: [0, 0, -1], deg: angle(T.frontL, box._openFront), back: false }
        ]
        function drawFlap(f) {
            box._poly(ctx, box._flapPts(f.a, f.b, f.shut, f.deg))
            box._cutAndFill(ctx, gap)
        }
        var i

        // ---- The box, squashed about its bottom ----
        ctx.save()
        ctx.translate(32, box._floor)
        ctx.scale(squashX, squashY)
        ctx.translate(-32, -box._floor)

        // Back flaps leaning away are behind everything.
        for (i = 0; i < flaps.length; ++i)
            if (flaps[i].back && flaps[i].deg > 90) drawFlap(flaps[i])

        // The inside, seen through the opening: two walls and the floor, dimmed.
        var lc = P(0, H, 1), fc = P(1, H, 1), rc = P(1, H, 0), bc = P(0, H, 0)
        ctx.save()
        box._poly(ctx, [bc, rc, fc, lc])
        ctx.clip()
        ctx.globalAlpha = 0.38
        box._poly(ctx, [P(0, 0, 0), P(0, H, 0), P(0, H, 1), P(0, 0, 1)]); ctx.fill()
        ctx.globalAlpha = 0.24
        box._poly(ctx, [P(0, 0, 0), P(0, H, 0), P(1, H, 0), P(1, 0, 0)]); ctx.fill()
        ctx.globalAlpha = 0.12
        box._poly(ctx, [P(0, 0, 0), P(1, 0, 0), P(1, 0, 1), P(0, 0, 1)]); ctx.fill()
        ctx.globalAlpha = 1
        ctx.restore()

        // The heart, which the front walls hide once it is in.
        if (fall < 1) {
            ctx.save()
            ctx.beginPath()
            ctx.moveTo(lc[0] - 40, lc[1])
            ctx.lineTo(fc[0], fc[1])
            ctx.lineTo(rc[0] + 40, rc[1])
            ctx.lineTo(rc[0] + 40, -40)
            ctx.lineTo(lc[0] - 40, -40)
            ctx.closePath()
            ctx.clip()
            ctx.translate(32, heartY)
            ctx.rotate(heartTilt)
            box._heartPath(ctx, heartS)
            box._cutAndFill(ctx, gap)
            ctx.restore()
        }

        // The two front walls, with the little house on the left one.
        box._poly(ctx, [P(0, 0, 1), P(1, 0, 1), P(1, H, 1), P(0, H, 1)])
        box._cutAndFill(ctx, gap)
        box._poly(ctx, [P(1, 0, 0), P(1, 0, 1), P(1, H, 1), P(1, H, 0)])
        box._cutAndFill(ctx, gap)

        function onLeft(u, v) { return P(u, v, 1) }
        ctx.globalCompositeOperation = "destination-out"
        ctx.lineWidth = gap
        ctx.lineCap = "round"
        box._poly(ctx, [onLeft(0.13, 0.12), onLeft(0.43, 0.12), onLeft(0.43, 0.36),
                        onLeft(0.28, 0.5), onLeft(0.13, 0.36)])
        ctx.stroke()
        box._poly(ctx, [onLeft(0.24, 0.12), onLeft(0.32, 0.12), onLeft(0.32, 0.27), onLeft(0.24, 0.27)])
        ctx.fill()
        ctx.globalCompositeOperation = "source-over"

        // Flaps over the opening stack in the order they shut; front flaps
        // still hanging open lie over the walls.
        for (i = 0; i < flaps.length; ++i)
            if (flaps[i].deg <= 90) drawFlap(flaps[i])
        for (i = 0; i < flaps.length; ++i)
            if (!flaps[i].back && flaps[i].deg > 90) drawFlap(flaps[i])

        ctx.restore()

        // ---- Sparkles ----
        var sp = T.sparks
        box._twinkle(ctx, 11, 11, 7, box._seg(t, sp[0]), 1.4 / scale)
        box._twinkle(ctx, 54, 8, 6, box._seg(t, sp[1]), 1.4 / scale)
        box._spark(ctx, 58, 22, 3.2, box._seg(t, sp[2]))
        box._spark(ctx, 5, 24, 2.6, box._seg(t, sp[3]))
        box._spark(ctx, 32, 5, 2.4, box._seg(t, sp[4]))
    }
}
