import QtQuick
import Vortex

// A details page's action: PillButton.qml's greys on a rounded rectangle, with the
// marks and the movement the game actions carry -- the heart that blooms, the
// wishlist box that shuts, the sweep while a download runs. Always as tall as
// the big one, so a row of them lines up whichever is in it.
Item {
    id: action

    property string label
    property string icon               // a LineIcon name
    // Draws HeartIcon in the icon's place.
    property bool heart: false
    // Draws HeartBoxIcon in the icon's place: shut while `active`, and
    // animated only by playHeartBox(), on the click that sets it.
    property bool heartBox: false
    function playHeartBox() { heartBoxIcon.play() }
    property bool active: false
    property bool available: true
    // The pad's selection, and whether the pad is on the action row at all.
    property bool focused: false
    property bool padOn: false
    property bool mouseInControl: true
    // The one the page is there for.
    property bool big: false

    property color restColor: Theme.pillRest
    property color hoverColor: Theme.pillHover
    property color ringColor: Theme.focusRing
    property color labelColor: action.filled ? Theme.inkOnBlue : Theme.textPrimary
    property color activeColor: Theme.blue
    // Shows a new state's colours at once and fades only for the pointer. For
    // Play: the library is redrawn as a game closes, and a fade begun just then
    // would hang on its first frame, a red button that already says Play.
    property bool instant: false
    property string iconSource: ""
    property int iconSize: 18
    // The launcher's spinner, in the icon's place while something is under way.
    property bool busy: false
    // Runs the game card's download sweep across the button.
    property bool sweeping: false
    // Keeps the ring drawn, focused or not.
    property bool outlined: false
    signal triggered()

    readonly property bool hovered: area.containsMouse
    readonly property bool emphasized:
        action.available && ((action.focused && action.padOn) || (area.containsMouse && action.mouseInControl))
    // A heart button keeps its own fill when set: the heart turning
    // activeColor (HeartIcon's bloom) is what says it is on.
    readonly property bool filled: action.active && !action.heart

    implicitWidth: pill.width
    implicitHeight: 52
    opacity: action.available ? 1.0 : 0.55

    Accessible.role: Accessible.Button
    Accessible.name: action.label
    Accessible.onPressAction: if (action.available) action.triggered()

    Rectangle {
        id: pill
        readonly property bool ringed: action.outlined || (action.focused && action.padOn)

        anchors.verticalCenter: parent.verticalCenter
        width: row.implicitWidth + (action.big ? 64 : 44)
        height: action.big ? 52 : 44
        radius: Theme.hoverRadius
        // How far the pointer's fade has come.
        property real hoverAmount: action.emphasized ? 1 : 0
        Behavior on hoverAmount { NumberAnimation { duration: 120 } }
        color: action.filled ? action.activeColor
             : action.instant ? Theme.blend(action.restColor, action.hoverColor, pill.hoverAmount)
             : action.emphasized ? action.hoverColor : action.restColor
        border.width: pill.ringed ? 3 : 0
        border.color: action.ringColor
        Behavior on color { enabled: !action.instant; ColorAnimation { duration: 120 } }

        // Inside the ring and under the label, so neither is crossed out by
        // the line, and masked to the button's round corners, which a clip alone
        // would leave square. The mask is a layer, so it is only switched on
        // while the sweep runs.
        LightSweep {
            anchors.fill: parent
            anchors.margins: pill.border.width
            visible: action.sweeping
            running: action.sweeping
            // Narrower than the card's 16px, which is heavy on a button this
            // tall, but mostly white core, with a 3px blue fringe behind it.
            lineWidth: 10
            coreWidth: 7
            layer.enabled: action.sweeping
            layer.effect: RoundedCorners { radius: Math.max(0, pill.radius - pill.border.width) }
        }

        Row {
            id: row
            anchors.centerIn: parent
            spacing: 10

            Loader {
                anchors.verticalCenter: parent.verticalCenter
                active: action.busy
                visible: action.busy
                width: action.iconSize + 2; height: width
                sourceComponent: Item {
                    // Swirling's ring fills 450 of its 800 units.
                    Swirling {
                        anchors.centerIn: parent
                        width: parent.width * 800 / 450; height: width
                        strokeWidth: 64
                        color: action.labelColor
                    }
                }
            }
            // Degrades to a text-only button if the asset is missing, rather
            // than leaving a blank gap.
            Image {
                anchors.verticalCenter: parent.verticalCenter
                visible: action.iconSource !== "" && status === Image.Ready
                source: action.iconSource
                // Decoded at twice the drawn size so it stays sharp on a
                // scaled display.
                sourceSize.width: action.iconSize * 2
                sourceSize.height: action.iconSize * 2
                width: visible ? action.iconSize : 0
                height: action.iconSize
                fillMode: Image.PreserveAspectFit
            }
            LineIcon {
                anchors.verticalCenter: parent.verticalCenter
                visible: action.icon !== ""
                name: action.icon
                size: 18
                color: action.labelColor
            }
            HeartIcon {
                anchors.verticalCenter: parent.verticalCenter
                visible: action.heart
                color: action.labelColor
                activeColor: action.activeColor
                active: action.heart && action.active
                size: 18
                onPopped: heartBurst.play()
            }
            HeartBoxIcon {
                id: heartBoxIcon
                anchors.verticalCenter: parent.verticalCenter
                visible: action.heartBox
                color: action.labelColor
                active: action.heartBox && action.active
                animateChanges: false
                size: 26
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                visible: action.label !== ""
                text: action.label
                color: action.labelColor
                font.pixelSize: action.big ? 18 : 16
                font.weight: Font.Bold
            }
        }

        // Comic pop lines off the button's top-left corner as the heart
        // fills -- just outside it, clear of the ring.
        ComicBurst {
            id: heartBurst
            x: -4; y: -4
            z: 2
        }

        MouseArea {
            id: area
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: action.busy ? Qt.BusyCursor
                       : action.available ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: if (action.available) action.triggered()
        }
    }
}
