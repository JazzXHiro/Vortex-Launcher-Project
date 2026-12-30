import QtQuick
import QtQuick.Controls
import Vortex
import "PictureFit.js" as PictureFit

// Placing a profile picture or banner in its frame: drag to move it, scroll or
// slide to zoom. The frame has the shape of the picture's place on the page, so
// what shows in it is what the page will show. Nothing changes until Save.
//
//     adjust.openFor("banner", url, 5.03, { zoom, cx, cy })
Popup {
    id: adjust

    property string slot: "avatar"
    property string source
    property real ratio: 1                 // the frame's width over its height
    // As last asked for; `box` holds them within what covers the frame.
    property real zoom: 1
    property real cx: 0.5
    property real cy: 0.5

    signal saved(real zoom, real cx, real cy)
    signal cancelled()

    readonly property bool loaded: image.status === Image.Ready
    readonly property var box: PictureFit.place(frame.width, frame.height,
                                                image.implicitWidth, image.implicitHeight,
                                                adjust.zoom, adjust.cx, adjust.cy)

    function openFor(slot, source, ratio, fit) {
        adjust.settled = false
        adjust.slot = slot
        adjust.ratio = ratio
        adjust.source = source
        adjust.zoom = fit && fit.zoom ? fit.zoom : 1
        adjust.cx = fit && fit.cx !== undefined ? fit.cx : 0.5
        adjust.cy = fit && fit.cy !== undefined ? fit.cy : 0.5
        adjust.open()
        content.forceActiveFocus()
    }

    // By so many pixels of the frame. From where the picture really is, so a
    // drag past the edge does not have to be undone before it moves back.
    function moveBy(dx, dy) {
        if (!adjust.loaded)
            return
        const at = adjust.box
        const next = PictureFit.place(frame.width, frame.height, image.implicitWidth,
                                      image.implicitHeight, adjust.zoom,
                                      at.cx - dx / at.width, at.cy - dy / at.height)
        adjust.cx = next.cx
        adjust.cy = next.cy
    }
    function zoomTo(value) {
        const at = adjust.box
        adjust.cx = at.cx
        adjust.cy = at.cy
        adjust.zoom = Math.max(1, Math.min(3, value))
    }
    function reset() {
        adjust.zoom = 1
        adjust.cx = 0.5
        adjust.cy = 0.5
    }

    // Set once Save or Cancel has answered, so closing does not answer twice.
    property bool settled: false
    function save() {
        if (!adjust.loaded || adjust.settled)
            return
        adjust.settled = true
        adjust.saved(adjust.box.zoom, adjust.box.cx, adjust.box.cy)
        adjust.close()
    }
    onAboutToHide: {
        if (!adjust.settled) {
            adjust.settled = true
            adjust.cancelled()
        }
    }
    onClosed: adjust.source = ""

    // The pad: the stick or D-pad moves, the right stick zooms.
    function navigate(direction) {
        const step = Math.max(8, frame.height * 0.04)
        adjust.moveBy(direction === "left" ? -step : direction === "right" ? step : 0,
                      direction === "up" ? -step : direction === "down" ? step : 0)
    }
    function padZoom(direction) {
        if (direction === "up" || direction === "right") adjust.zoomTo(adjust.zoom + 0.05)
        else adjust.zoomTo(adjust.zoom - 0.05)
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    dim: true
    padding: 40
    // Not by a press outside: a drag that ends there would throw the work away.
    closePolicy: Popup.CloseOnEscape

    Overlay.modal: Rectangle { color: Theme.scrim }
    background: Rectangle {
        color: Theme.bgPop
        radius: 14
        border.color: Theme.popBorder
        border.width: 1
    }

    contentItem: Column {
        id: content
        spacing: 24
        focus: true

        // Up to 876 x 456, less in a small window.
        readonly property real maxWidth: Math.min(876, (adjust.parent ? adjust.parent.width : 960) - 120)
        readonly property real maxHeight: Math.min(456, (adjust.parent ? adjust.parent.height : 780) - 380)

        Keys.onPressed: (event) => {
            switch (event.key) {
            case Qt.Key_Left:  adjust.navigate("left"); break
            case Qt.Key_Right: adjust.navigate("right"); break
            case Qt.Key_Up:    adjust.navigate("up"); break
            case Qt.Key_Down:  adjust.navigate("down"); break
            case Qt.Key_Plus:
            case Qt.Key_Equal: adjust.padZoom("up"); break
            case Qt.Key_Minus: adjust.padZoom("down"); break
            case Qt.Key_Return:
            case Qt.Key_Enter: adjust.save(); break
            default: return
            }
            event.accepted = true
        }

        Column {
            spacing: 8
            Text {
                text: adjust.slot === "banner" ? "Adjust banner image" : "Adjust profile picture"
                color: Theme.textPrimary
                font.pixelSize: 28; font.weight: Font.Bold; font.letterSpacing: -0.6
            }
            Text {
                text: "Drag the picture to move it. Scroll or use the slider to zoom."
                color: Theme.textSecondary
                font.pixelSize: 16
            }
        }

        Item {
            width: content.maxWidth
            height: frame.height

            Rectangle {
                id: frame
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.round(Math.min(content.maxWidth, content.maxHeight * adjust.ratio))
                height: Math.round(frame.width / adjust.ratio)
                color: Theme.bgWindow
                clip: true

                Image {
                    id: image
                    x: adjust.box.x
                    y: adjust.box.y
                    width: adjust.box.width
                    height: adjust.box.height
                    source: adjust.source
                    fillMode: Image.Stretch
                    asynchronous: true
                    mipmap: true
                }

                // Thirds, to line the picture up by.
                Repeater {
                    model: adjust.loaded ? 2 : 0
                    Rectangle {
                        required property int index
                        x: Math.round(frame.width * (index + 1) / 3)
                        width: 1; height: frame.height
                        color: Theme.ghostLineFaint
                    }
                }
                Repeater {
                    model: adjust.loaded ? 2 : 0
                    Rectangle {
                        required property int index
                        y: Math.round(frame.height * (index + 1) / 3)
                        width: frame.width; height: 1
                        color: Theme.ghostLineFaint
                    }
                }
                Text {
                    anchors.centerIn: parent
                    visible: !adjust.loaded
                    text: image.status === Image.Error ? "The picture could not be shown." : "Opening the picture…"
                    color: Theme.textSecondary
                    font.pixelSize: 16
                }

                MouseArea {
                    anchors.fill: parent
                    property point from
                    cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                    onPressed: (mouse) => {
                        from = Qt.point(mouse.x, mouse.y)
                        content.forceActiveFocus()
                    }
                    onPositionChanged: (mouse) => {
                        adjust.moveBy(mouse.x - from.x, mouse.y - from.y)
                        from = Qt.point(mouse.x, mouse.y)
                    }
                    onWheel: (wheel) => {
                        const notches = (wheel.angleDelta.y || wheel.pixelDelta.y) / 120
                        adjust.zoomTo(adjust.zoom * Math.pow(1.1, notches))
                    }
                }
            }
            // What the round picture keeps of the square one.
            Rectangle {
                anchors.fill: frame
                visible: adjust.slot !== "banner"
                radius: width / 2
                color: "transparent"
                border.color: Theme.focusRing
                border.width: 1
                opacity: 0.6
            }
            Rectangle {
                anchors { fill: frame; margins: -2 }
                color: "transparent"
                border.color: Theme.focusRing
                border.width: 2
            }
        }

        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 16

            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: "Zoom"
                color: Theme.textBody
                font.pixelSize: 16
            }
            Slider {
                id: slider
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(420, content.maxWidth - 200)
                implicitHeight: 44
                padding: 0
                from: 1; to: 3
                // The arrow keys move the picture, whatever was clicked last.
                focusPolicy: Qt.NoFocus
                Binding {
                    target: slider
                    property: "value"
                    value: adjust.zoom
                    when: !slider.pressed
                }
                onMoved: adjust.zoomTo(slider.value)
                HoverHandler { cursorShape: Qt.PointingHandCursor }

                background: Rectangle {
                    y: (slider.height - height) / 2
                    width: slider.width; height: 6; radius: 3
                    color: Theme.bgInert
                    Rectangle {
                        width: slider.handle.x + slider.handle.width / 2
                        height: parent.height; radius: 3
                        color: Theme.blue
                    }
                }
                handle: Rectangle {
                    x: slider.visualPosition * (slider.width - width)
                    y: (slider.height - height) / 2
                    width: 20; height: 20; radius: 10
                    color: slider.pressed ? Theme.bgPressed : Theme.accent
                }
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: 64
                horizontalAlignment: Text.AlignRight
                text: Math.round(adjust.zoom * 100) + "%"
                color: Theme.textBody
                font.pixelSize: 16
            }
        }

        Item {
            width: content.maxWidth
            height: 44
            PillButton {
                text: "Reset"
                onClicked: adjust.reset()
            }
            Row {
                anchors.right: parent.right
                spacing: 12
                PillButton {
                    text: "Cancel"
                    onClicked: adjust.close()
                }
                PillButton {
                    text: "Save"
                    kind: "primary"
                    enabled: adjust.loaded
                    onClicked: adjust.save()
                }
            }
        }
    }
}
