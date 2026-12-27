pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Effects
import QtQuick.Shapes
import Vortex

// The profile page's line graph of hours played. One point per hour, or per
// day; the line stops at the present. The mouse over a point lists the games
// played then, and a click, or the pad, keeps the list up.
Item {
    id: chart

    // What VortexBridge::profileActivity() returned, its view included.
    property var activity: ({})
    readonly property string view: chart.activity.view || "Hourly"
    property real unit: 1                  // the page's scale
    // The period showing is the one going on now.
    property bool atPresent: false
    property bool mouseInControl: true
    property bool padFocused: false

    // The point picked, or -1; `listing` while its games are shown.
    property int selected: -1
    property bool listing: false
    onActivityChanged: {
        chart.selected = -1
        chart.listing = false
    }

    readonly property var points: chart.activity.points || []
    readonly property int count: chart.points.length
    readonly property int reached: Math.min(chart.count, chart.activity.reached || 0)

    readonly property real axisWidth: 60 * chart.unit
    readonly property real headroom: 44 * chart.unit
    readonly property real footroom: 40 * chart.unit
    readonly property real plotWidth: Math.max(0, chart.width - chart.axisWidth)
    readonly property real plotHeight: Math.max(0, chart.height - chart.headroom - chart.footroom)
    readonly property real axisY: chart.headroom + chart.plotHeight
    readonly property real slotWidth: chart.count > 0 ? chart.plotWidth / chart.count : 0

    // Three steps up the side: twenty minutes each for an hour, whole hours
    // for a day, at least two and enough to hold the busiest.
    readonly property int tickSeconds: {
        if (chart.view === "Hourly")
            return 1200
        let most = 0
        for (const point of chart.points)
            most = Math.max(most, point.seconds)
        return Math.max(2, Math.ceil(most / 3600 / 3 - 0.001)) * 3600
    }
    readonly property real axisTop: chart.tickSeconds * 3

    // "5h 25m", "3h", "25m".
    function duration(seconds) {
        const minutes = Math.round(seconds / 60)
        const h = Math.floor(minutes / 60), m = minutes % 60
        return h === 0 ? m + "m" : m === 0 ? h + "h" : h + "h " + m + "m"
    }

    function pointX(i) { return (i + 0.5) * chart.slotWidth }
    // 0 for a point that is not there: switching from a month to a week, a
    // binding can still ask for the 31st.
    function secondsAt(i) { return i < chart.points.length ? chart.points[i].seconds : 0 }
    function pointY(i) {
        return chart.headroom + chart.plotHeight
               * (1 - Math.min(1, chart.secondsAt(i) / chart.axisTop))
    }

    function slotDate(i) {
        const parts = String(chart.activity.firstDay || "").split("-")
        return new Date(Number(parts[0]), Number(parts[1]) - 1, Number(parts[2]) + i)
    }
    // Under the axis: every third hour, the weekday, the day of the month.
    function axisLabel(i) {
        if (chart.view === "Hourly")
            return i % 3 === 0 ? String(i).padStart(2, "0") + ":00" : ""
        if (chart.view === "Weekly")
            return ["Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"][i] || ""
        return chart.slotWidth >= 26 || i % 2 === 0 ? String(i + 1) : ""
    }
    function slotTitle(i) {
        if (chart.view === "Hourly") {
            const hour = (h) => String(h % 24).padStart(2, "0") + ":00"
            return hour(i) + " – " + hour(i + 1)
        }
        return chart.slotDate(i).toLocaleDateString(Qt.locale("en"), "dddd d MMMM")
    }

    // A smooth line through every point. The slope at each is held to what
    // keeps the curve between its neighbours (Fritsch and Carlson's rule), so it
    // never dips below nothing played or rises above the hours there were.
    readonly property string curve: {
        const n = chart.reached, dx = chart.slotWidth
        if (n < 2 || dx <= 0)
            return ""
        const y = [], rise = [], slope = []
        for (let i = 0; i < n; ++i)
            y.push(chart.pointY(i))
        for (let i = 0; i < n - 1; ++i)
            rise.push((y[i + 1] - y[i]) / dx)
        for (let i = 0; i < n; ++i) {
            const a = i > 0 ? rise[i - 1] : rise[0], b = i < n - 1 ? rise[i] : rise[n - 2]
            slope.push(a * b <= 0 ? 0 : 2 * a * b / (a + b))
        }
        let path = "M " + chart.pointX(0).toFixed(2) + " " + y[0].toFixed(2)
        for (let i = 0; i < n - 1; ++i) {
            const x = chart.pointX(i)
            path += " C " + [x + dx / 3, y[i] + slope[i] * dx / 3,
                             x + 2 * dx / 3, y[i + 1] - slope[i + 1] * dx / 3,
                             x + dx, y[i + 1]].map((v) => v.toFixed(2)).join(" ")
        }
        return path
    }

    // The same line closed along the axis, for the fade under it.
    readonly property string curveArea: chart.curve === "" ? ""
        : chart.curve + " L " + chart.pointX(chart.reached - 1).toFixed(2) + " " + chart.axisY.toFixed(2)
          + " L " + chart.pointX(0).toFixed(2) + " " + chart.axisY.toFixed(2) + " Z"

    // The figures over the line: its peaks, the small ones left out and the
    // highest one marked. The rest are under the mouse.
    readonly property var notes: {
        const minutes = []
        for (let i = 0; i < chart.reached; ++i)
            minutes.push(Math.round(chart.secondsAt(i) / 60))
        const most = Math.max(0, ...minutes), best = minutes.lastIndexOf(most)
        const out = []
        minutes.forEach((here, i) => {
            const before = i > 0 ? minutes[i - 1] : 0, after = i < minutes.length - 1 ? minutes[i + 1] : 0
            // The last of a level stretch speaks for all of it.
            if (here >= 1 && here >= before && here > after && (i === best || here >= most * 0.3))
                out.push({ text: chart.duration(here * 60), x: chart.pointX(i), y: chart.pointY(i),
                           highest: i === best })
        })
        return out
    }

    function step(direction) {
        if (chart.reached === 0)
            return
        if (chart.selected < 0)
            chart.selected = chart.reached - 1
        else
            chart.selected = Math.max(0, Math.min(chart.reached - 1,
                                      chart.selected + (direction === "right" ? 1 : -1)))
    }
    function toggleListing() {
        if (chart.selected < 0)
            chart.step("right")
        chart.listing = chart.selected >= 0 && !chart.listing
    }

    // The point the mouse is over, and the one whose games are listed.
    readonly property int hovered: plotArea.containsMouse && chart.mouseInControl
                                   && plotArea.slot < chart.reached ? plotArea.slot : -1
    readonly property int listed: chart.listing ? chart.selected : chart.hovered

    // ── The grid ────────────────────────────────────────────────────────────
    Repeater {
        model: 4
        delegate: Item {
            id: tick
            required property int index
            readonly property real lineY: chart.headroom + chart.plotHeight * (1 - tick.index / 3)
            Text {
                x: 0
                y: tick.lineY - height / 2
                text: chart.view === "Hourly" ? tick.index * 20 + "m"
                                              : tick.index * chart.tickSeconds / 3600 + "h"
                color: Theme.textMuted
                font.pixelSize: Math.max(11, 16 * chart.unit)
            }
            Rectangle {
                x: chart.axisWidth
                y: Math.round(tick.lineY)
                width: chart.plotWidth
                height: 1
                color: tick.index === 0 ? Theme.borderControl : Theme.borderQuiet
            }
        }
    }

    Item {
        id: plot
        x: chart.axisWidth
        width: chart.plotWidth
        height: chart.height

        Repeater {
            model: chart.count
            delegate: Text {
                required property int index
                readonly property bool today: chart.atPresent && chart.view !== "Hourly"
                                              && index === chart.reached - 1
                x: chart.pointX(index) - width / 2
                y: chart.height - height - 4 * chart.unit
                text: chart.axisLabel(index)
                color: today ? Theme.textPrimary : Theme.textMuted
                font { pixelSize: Math.max(11, 16 * chart.unit); weight: today ? Font.DemiBold : Font.Normal }
            }
        }

        // The point under the mouse, or picked.
        Rectangle {
            readonly property int at: chart.selected >= 0 && (chart.listing || chart.padFocused)
                                      ? chart.selected : chart.hovered
            visible: at >= 0
            x: Math.round(at * chart.slotWidth)
            y: chart.headroom
            width: Math.round(chart.slotWidth)
            height: chart.plotHeight
            gradient: Gradient {
                GradientStop { position: 0.0; color: Qt.alpha(Theme.steamAccent, 0.04) }
                GradientStop { position: 1.0; color: Qt.alpha(Theme.steamAccent, 0.2) }
            }
        }

        Shape {
            anchors.fill: parent
            visible: chart.reached > 1
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeWidth: -1
                fillGradient: LinearGradient {
                    x1: 0; y1: chart.headroom
                    x2: 0; y2: chart.axisY
                    GradientStop { position: 0.0; color: Qt.alpha(Theme.steamAccent, 0.34) }
                    GradientStop { position: 1.0; color: Qt.alpha(Theme.steamAccent, 0) }
                }
                PathSvg { path: chart.curveArea }
            }
            ShapePath {
                strokeColor: Theme.steamAccent
                strokeWidth: Math.max(1.5, 2 * chart.unit)
                fillColor: "transparent"
                joinStyle: ShapePath.RoundJoin
                capStyle: ShapePath.RoundCap
                PathSvg { path: chart.curve }
            }
        }
        // One point makes no line: the first hour of a day, a Monday.
        Rectangle {
            visible: chart.reached === 1
            width: Math.max(12, 24 * chart.unit)
            height: Math.max(2, 4 * chart.unit)
            radius: height / 2
            x: chart.count > 0 ? chart.pointX(0) - width / 2 : 0
            y: chart.reached === 1 ? chart.pointY(0) - height / 2 : 0
            color: Theme.steamAccent
        }

        Repeater {
            model: chart.notes
            delegate: Text {
                required property var modelData
                // Out of the way of the list, which says it all.
                visible: chart.listed < 0
                x: Math.max(0, Math.min(chart.plotWidth - width, modelData.x - width / 2))
                y: modelData.y - height - 10 * chart.unit
                text: modelData.text
                color: modelData.highest ? Theme.textPrimary : Theme.textSecondary
                font { pixelSize: modelData.highest ? Math.max(13, 20 * chart.unit) : Math.max(11, 16 * chart.unit)
                       weight: modelData.highest ? Font.DemiBold : Font.Normal }
            }
        }

        MouseArea {
            id: plotArea
            readonly property int slot: chart.slotWidth > 0
                ? Math.max(0, Math.min(chart.count - 1, Math.floor(mouseX / chart.slotWidth))) : -1
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: chart.hovered >= 0 ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: {
                const same = chart.listing && chart.selected === plotArea.slot
                chart.selected = plotArea.slot < chart.reached ? plotArea.slot : -1
                chart.listing = chart.selected >= 0 && !same
            }
        }

        // ── The listed hour's or day's games ────────────────────────────────
        Rectangle {
            id: card
            readonly property var point: chart.listed >= 0 && chart.listed < chart.count
                                         ? chart.points[chart.listed] : null
            readonly property var games: card.point ? card.point.games : []
            readonly property int most: 6

            visible: card.point !== null
            width: Math.max(250, 320 * chart.unit)
            height: cardColumn.implicitHeight + 28
            // Beside the slot, on whichever side has the room.
            x: {
                const right = (chart.listed + 1) * chart.slotWidth + 12
                return right + card.width <= chart.plotWidth
                       ? right : Math.max(0, chart.listed * chart.slotWidth - card.width - 12)
            }
            y: Math.max(0, Math.min(chart.headroom, chart.height - card.height))
            z: 5
            radius: 14
            color: Theme.bgControl
            border.color: Theme.borderControl

            RectangularShadow {
                z: -1
                anchors.fill: parent
                radius: card.radius
                offset.y: 12
                blur: 36
                color: Theme.dim
            }

            Column {
                id: cardColumn
                x: 16; y: 14
                width: card.width - 32
                spacing: 8
                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: chart.listed >= 0 ? chart.slotTitle(chart.listed) : ""
                    color: Theme.textSecondary
                    font.pixelSize: 14
                }
                Text {
                    text: card.games.length === 0 ? "Nothing played" : chart.duration(card.point.seconds)
                    color: Theme.textPrimary
                    font { pixelSize: 26; weight: Font.DemiBold }
                }
                Repeater {
                    model: card.games.slice(0, card.most)
                    delegate: Item {
                        id: gameRow
                        required property var modelData
                        width: cardColumn.width
                        height: 22
                        Text {
                            anchors { left: parent.left; right: gameTime.left; rightMargin: 12 }
                            elide: Text.ElideRight
                            text: gameRow.modelData.name
                            color: Theme.textBody
                            font.pixelSize: 15
                        }
                        Text {
                            id: gameTime
                            anchors.right: parent.right
                            text: gameRow.modelData.seconds < 60 ? "<1m" : chart.duration(gameRow.modelData.seconds)
                            color: Theme.textSecondary
                            font.pixelSize: 15
                        }
                    }
                }
                Text {
                    visible: card.games.length > card.most
                    text: "and " + (card.games.length - card.most) + " more"
                    color: Theme.textSecondary
                    font.pixelSize: 14
                }
            }
        }
    }
}
