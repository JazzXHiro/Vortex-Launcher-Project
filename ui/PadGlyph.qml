pragma ComponentBehavior: Bound
import QtQuick
import Vortex

// One controller button. The face buttons are glossy black glass domes with a
// coloured letter, loaded from assets/pad_*.png; the bumpers, triggers, Start
// and the sticks are drawn as dark keycaps with a white label, so the coloured
// four stay the eye-catchers.
//
// button: "A" "B" "X" "Y" "LB" "RB" "LT" "RT" "Start" "Back" "LS" "RS"
Item {
    id: glyph

    property string button: "A"
    // Height; the bumpers and triggers are wider than tall.
    property real size: 20

    readonly property bool face: ["A", "B", "X", "Y"].indexOf(glyph.button) >= 0
    readonly property bool bumper: glyph.button === "LB" || glyph.button === "RB"
    readonly property bool trigger: glyph.button === "LT" || glyph.button === "RT"
    readonly property bool stick: glyph.button === "LS" || glyph.button === "RS"

    // Narrow, heavy capitals, as on the pad itself; Bahnschrift ships with
    // Windows 10 and 11, Segoe UI is the fallback anywhere else.
    readonly property string letterFont: {
        const families = Qt.fontFamilies()
        const wanted = ["Bahnschrift SemiBold Condensed", "Bahnschrift Condensed", "Bahnschrift"]
        for (let i = 0; i < wanted.length; ++i)
            if (families.indexOf(wanted[i]) >= 0)
                return wanted[i]
        return "Segoe UI"
    }

    implicitHeight: glyph.size
    implicitWidth: glyph.bumper || glyph.trigger ? Math.round(glyph.size * 1.6) : glyph.size
    width: implicitWidth
    height: implicitHeight

    // ── A / B / X / Y ───────────────────────────────────────────────────────
    // Black glass domes with the letter in colour, from assets/pad_*.png
    // (tools/make_pad_buttons.py). The disc fills ~94% of the image, the rest
    // is its shadow, so the image is drawn slightly larger than the glyph.
    Image {
        visible: glyph.face
        anchors.centerIn: parent
        width: parent.width * 1.06
        height: width
        source: glyph.face ? "assets/pad_" + glyph.button.toLowerCase() + ".png" : ""
        fillMode: Image.PreserveAspectFit
        smooth: true
        mipmap: true
        asynchronous: false
    }

    // ── Bumpers, triggers, Start, Back and the sticks ───────────────────────
    Rectangle {
        id: cap
        visible: !glyph.face
        anchors.fill: parent
        // Bumpers are pills, triggers are rounded on top and square below
        // (the patch at the bottom squares those corners off), the rest round.
        radius: glyph.bumper ? height / 2 : glyph.trigger ? height * 0.42 : width / 2
        color: "#2A2E35"
        border.width: Math.max(1, glyph.size * 0.06)
        border.color: "#8A919C"

        Rectangle {
            visible: glyph.trigger
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: parent.height * 0.45
            color: cap.color
            border.width: cap.border.width
            border.color: cap.border.color
            // Hides the patch's own top edge, so only the outline shows.
            Rectangle {
                anchors { left: parent.left; right: parent.right; top: parent.top
                          leftMargin: cap.border.width; rightMargin: cap.border.width }
                height: cap.border.width
                color: cap.color
            }
        }

        // LB / RB / LT / RT / LS / RS
        Text {
            visible: glyph.bumper || glyph.trigger || glyph.stick
            anchors.centerIn: parent
            text: glyph.button
            color: "#FFFFFF"
            font.family: glyph.letterFont
            font.weight: Font.Bold
            font.pixelSize: Math.round(glyph.size * (glyph.stick ? 0.44 : 0.52))
        }

        // Start: three bars. Back: two overlapping windows.
        Column {
            visible: glyph.button === "Start"
            anchors.centerIn: parent
            spacing: Math.max(1, glyph.size * 0.08)
            Repeater {
                model: 3
                delegate: Rectangle {
                    width: glyph.size * 0.42
                    height: Math.max(1, glyph.size * 0.08)
                    radius: height / 2
                    color: "#FFFFFF"
                }
            }
        }
        Item {
            visible: glyph.button === "Back"
            anchors.centerIn: parent
            width: glyph.size * 0.48; height: glyph.size * 0.4
            Rectangle {
                x: 0; y: parent.height * 0.3
                width: parent.width * 0.7; height: parent.height * 0.7
                color: "transparent"
                border.width: Math.max(1, glyph.size * 0.07); border.color: "#FFFFFF"
            }
            Rectangle {
                x: parent.width * 0.3; y: 0
                width: parent.width * 0.7; height: parent.height * 0.7
                color: cap.color
                border.width: Math.max(1, glyph.size * 0.07); border.color: "#FFFFFF"
            }
        }
    }
}
