pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Effects
import Vortex

// The light menu down the left side: every tab, and Settings at its foot. It
// is folded away to the button in its corner until the pointer comes to that,
// and folds away again once the pointer has left the menu.
Item {
    id: menu

    property bool open: false
    property var items: []             // the tabs, top to bottom
    property string current: ""        // the one showing, or "Settings"
    property bool mouseInControl: true
    property bool reducedMotion: false
    property bool padHintsShown: false
    // Room taken from the page beside it.
    readonly property real barSize: 64
    property real fullWidth: 300

    signal toggled()
    signal picked(string item)
    signal settingsRequested()
    signal homeRequested()

    width: menu.fullWidth

    // The pointer's part in it: the corner opens the menu, anywhere outside the
    // menu closes it. The short wait lets it brush past the corner, on its way
    // to Back beside it, without the page moving. While the pad is in control
    // the pointer only lies where it was left, and changes nothing.
    // The handler is the menu's own, over the part of it that shows: on an item
    // lying over the buttons it would keep the pointer from them.
    containmentMask: Item {
        width: menu.open ? menu.fullWidth : menu.barSize
        height: menu.open ? menu.height : menu.barSize
    }
    HoverHandler {
        id: menuHover
        onHoveredChanged: hoverWait.restart()
    }
    Timer {
        id: hoverWait
        interval: 100
        onTriggered: if (menu.mouseInControl && menu.open !== menuHover.hovered) menu.toggled()
    }
    onMouseInControlChanged: if (menu.mouseInControl) hoverWait.restart()

    // A click on the corner as the menu opens under the pointer was meant to
    // open it, not to close it again.
    onOpenChanged: if (menu.open) justOpened.restart()
    Timer { id: justOpened; interval: 500 }
    function press() {
        hoverWait.stop()
        if (!menu.open || !justOpened.running)
            menu.toggled()
    }

    // Slides out past the window's edge. The page beside it takes the room at
    // once rather than laying its cards out again on every frame.
    Rectangle {
        id: rail
        width: menu.fullWidth
        height: menu.height
        x: menu.open ? 0 : -menu.fullWidth
        visible: x > -menu.fullWidth
        color: Theme.menuBg
        Behavior on x {
            NumberAnimation { duration: menu.reducedMotion ? 0 : 180; easing.type: Easing.OutCubic }
        }

        // Nothing under the menu gets the pointer.
        MouseArea { anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.AllButtons
                    onWheel: (wheel) => wheel.accepted = true }

        // The top bar carries on over the menu, so that the button in its corner
        // sits in one unbroken strip.
        Rectangle {
            width: parent.width
            height: menu.barSize
            color: Theme.bgBar
        }

        // The name opens the start screen, where the mood is picked.
        Text {
            id: wordmark
            x: 82
            height: menu.barSize
            verticalAlignment: Text.AlignVCenter
            text: "Vortex"
            color: Theme.textPrimary
            font.pixelSize: 28; font.weight: Font.Black; font.letterSpacing: -1.1
            Accessible.role: Accessible.Button
            Accessible.name: "Vortex, open the start screen"
            Accessible.onPressAction: menu.homeRequested()
            HoverFill {
                shown: wordmarkArea.containsMouse && menu.mouseInControl
                reachY: -12
            }
            MouseArea {
                id: wordmarkArea
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: menu.homeRequested()
            }
        }

        Column {
            x: 14
            y: menu.barSize + 26
            width: menu.fullWidth - 28
            Repeater {
                model: menu.items
                Entry {
                    required property string modelData
                    label: modelData
                    onPressed: menu.picked(modelData)
                }
            }
        }

        Entry {
            anchors { left: parent.left; leftMargin: 14; bottom: parent.bottom; bottomMargin: 22 }
            width: menu.fullWidth - 28
            label: "Settings"
            gear: true
            fontSize: 18
            onPressed: menu.settingsRequested()

            PadGlyph {
                visible: menu.padHintsShown
                anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
                button: "Start"
                size: 22
            }
        }
    }

    // Above the rail: it stays in its corner while the rail comes and goes. Only
    // its lines are drawn, on whatever the bar shows there -- its colour or a
    // game's banner. The whole corner takes the click.
    Item {
        id: burger
        readonly property bool hovered: burgerArea.containsMouse && menu.mouseInControl
        width: menu.barSize; height: menu.barSize
        Accessible.role: Accessible.Button
        Accessible.name: menu.open ? "Close the menu" : "Open the menu"
        Accessible.onPressAction: menu.toggled()

        Rectangle {
            anchors.centerIn: parent
            width: 44; height: 44; radius: Theme.hoverRadius
            color: burgerArea.pressed ? Theme.barPressed : Theme.barHover
            opacity: burger.hovered ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 120 } }
        }
        // Three lines that fold into a cross, in step with the rail.
        Item {
            id: lines
            anchors.centerIn: parent
            width: 20; height: 20
            property real fold: menu.open ? 1 : 0
            Behavior on fold {
                NumberAnimation { duration: menu.reducedMotion ? 0 : 180; easing.type: Easing.OutCubic }
            }
            Repeater {
                model: [-1, 0, 1]
                Rectangle {
                    required property int modelData
                    anchors.centerIn: parent
                    anchors.verticalCenterOffset: modelData * 6 * (1 - lines.fold)
                    width: 20; height: 2.4; radius: 1.2
                    antialiasing: true
                    rotation: -45 * modelData * lines.fold
                    opacity: modelData === 0 ? 1 - lines.fold : 1
                    color: Theme.textPrimary
                }
            }
        }
        MouseArea {
            id: burgerArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: menu.press()
        }
    }

    component Entry: Rectangle {
        id: entry
        property string label
        property bool gear: false          // Settings' cog, which rolls once per hover
        property int fontSize: 21
        readonly property bool here: menu.current === entry.label
        readonly property bool hovered: entryArea.containsMouse && menu.mouseInControl
        signal pressed()

        onHoveredChanged: if (entry.gear && entry.hovered && !menu.reducedMotion && !cog.running) cog.restart()

        width: parent ? parent.width : 0
        height: 46
        radius: 6
        color: entry.here ? Theme.menuSelected : entry.hovered ? Theme.menuHover : "transparent"

        Accessible.role: Accessible.Button
        Accessible.name: entry.label
        Accessible.onPressAction: entry.pressed()

        Row {
            x: 14
            anchors.verticalCenter: parent.verticalCenter
            spacing: 14
            // 180 frames at 60 fps, 56 px cells on a 15x12 sheet. One full roll
            // per hover; it finishes even if the pointer leaves. The cog fills
            // little more than half its cell, so the cell reaches past the
            // room it is given. White on the sheet, so it takes the label's ink.
            Item {
                anchors.verticalCenter: parent.verticalCenter
                visible: entry.gear
                width: 22; height: 22
                AnimatedSprite {
                    id: cog
                    anchors.centerIn: parent
                    width: 38; height: 38
                    source: entry.gear ? "assets/settings_roll.png" : ""
                    frameWidth: 56; frameHeight: 56
                    frameCount: 180
                    frameRate: 60
                    loops: 1
                    running: false
                    interpolate: false
                    smooth: true
                    layer.enabled: entry.gear
                    layer.smooth: true
                    layer.effect: MultiEffect {
                        colorization: 1
                        colorizationColor: entryText.color
                    }
                }
            }
            Text {
                id: entryText
                anchors.verticalCenter: parent.verticalCenter
                text: entry.label
                color: entry.here ? Theme.menuSelectedInk : Theme.menuInk
                font.pixelSize: entry.fontSize
                font.weight: entry.here ? Font.Bold : Font.DemiBold
            }
        }
        MouseArea {
            id: entryArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: entry.pressed()
        }
    }
}
