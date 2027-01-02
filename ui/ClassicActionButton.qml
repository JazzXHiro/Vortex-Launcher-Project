pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Vortex

// A button in the previous game page's action row, and the Play button on its
// scrolled bar. Pointing at one lightens it; the pad's selection wears a white
// ring just outside it, so neither changes the button's size or shoves the
// ones beside it.
Rectangle {
    id: action

    property string label
    // The longest word the label ever shows. Its room is kept, so the row holds
    // still when the label changes: beside the icon, or around both of them
    // when the label is centred.
    property string reserve: ""
    property bool centred: false
    property int labelSize: 16
    property bool strong: false

    // One of these stands before the label.
    property string iconSource: ""
    property int iconSize: 22
    property string lineIcon: ""
    // HeartIcon, which blooms red and pops as `active` is set.
    property bool heart: false
    // HeartBoxIcon: shut while `active`, and animated only by playHeartBox(),
    // on the click that sets it.
    property bool heartBox: false
    function playHeartBox() { heartBoxIcon.play() }
    // The launcher's spinner, in the icon's place while something is under way.
    property bool busy: false
    // A small switch after the label, thrown while `active`.
    property bool hasSwitch: false

    property bool active: false
    property bool available: true
    // Pad focus, already gated on the pad being in control by the page.
    property bool focused: false
    property bool mouseInControl: true
    property int minimumWidth: 0
    property int sidePadding: 20
    property string tip: ""

    property color restColor: ClassicTheme.button
    property color hoverColor: ClassicTheme.buttonHover
    property color labelColor: ClassicTheme.textPrimary
    property color hoverLabelColor: action.labelColor
    // Shows a new state's colours at once and fades only for the pointer. For
    // Play: the library is redrawn as a game closes, and a fade begun just then
    // would hang on its first frame, a red button that already says Play.
    property bool instant: false
    property color lineColor: "transparent"
    property int lineWidth: 0
    // Runs the game card's download sweep across the button.
    property bool sweeping: false
    signal triggered()

    readonly property bool hovered: actionArea.containsMouse && action.mouseInControl
    readonly property bool emphasized: action.available && (action.focused || action.hovered)

    implicitHeight: 52
    implicitWidth: Math.max(action.minimumWidth,
                            Math.ceil(actionRow.implicitWidth
                                      + (action.centred ? Math.max(0, held.implicitWidth - labelText.implicitWidth) : 0))
                            + 2 * action.sidePadding)
    radius: 8
    opacity: action.available ? 1.0 : 0.55
    // How far the pointer's fade has come.
    property real hoverAmount: action.emphasized ? 1 : 0
    Behavior on hoverAmount { NumberAnimation { duration: 150 } }
    color: action.instant ? Theme.blend(action.restColor, action.hoverColor, action.hoverAmount)
         : action.emphasized ? action.hoverColor : action.restColor
    border.width: action.lineWidth
    border.color: action.lineColor
    Behavior on color { enabled: !action.instant; ColorAnimation { duration: 150 } }

    Accessible.role: Accessible.Button
    Accessible.name: action.label !== "" ? action.label : action.tip
    Accessible.focused: action.focused
    Accessible.onPressAction: if (action.available) action.triggered()

    // The reserved word, measured and never drawn.
    Text {
        id: held
        visible: false
        text: action.reserve
        font: labelText.font
    }

    // Inside the outline and under the label, so neither is crossed out by the
    // line, and masked to the rounded corners, which a clip alone would leave
    // square. The mask is a layer, so it is only on while the sweep runs.
    LightSweep {
        anchors.fill: parent
        anchors.margins: action.lineWidth
        visible: action.sweeping
        running: action.sweeping
        // Narrower than the card's 16px, which is heavy on a button this tall,
        // but mostly white core, with a thin blue fringe behind it.
        lineWidth: 10
        coreWidth: 7
        layer.enabled: action.sweeping
        layer.effect: RoundedCorners { radius: Math.max(0, action.radius - action.lineWidth) }
    }

    Row {
        id: actionRow
        anchors.centerIn: parent
        spacing: 10

        // Degrades to a text-only button if the asset is missing, rather than
        // leaving a blank gap.
        Image {
            anchors.verticalCenter: parent.verticalCenter
            visible: action.iconSource !== "" && status === Image.Ready
            source: action.iconSource
            // Decoded at twice the drawn size so it stays sharp on a scaled display.
            sourceSize.width: action.iconSize * 2
            sourceSize.height: action.iconSize * 2
            width: action.iconSize; height: action.iconSize
            fillMode: Image.PreserveAspectFit
        }
        // Swirling's ring fills 450 of its 800 units, so it is drawn larger than
        // the room it takes.
        Item {
            anchors.verticalCenter: parent.verticalCenter
            visible: action.busy
            width: action.iconSize + 2; height: width
            Swirling {
                anchors.centerIn: parent
                width: Math.round(parent.width * 800 / 450); height: width
                running: action.busy
                color: action.labelColor
                strokeWidth: 64
            }
        }
        LineIcon {
            anchors.verticalCenter: parent.verticalCenter
            visible: action.lineIcon !== ""
            name: action.lineIcon
            color: action.labelColor
            size: action.iconSize
            weight: 48 / action.iconSize   // 2px, whatever the size
        }
        HeartIcon {
            anchors.verticalCenter: parent.verticalCenter
            visible: action.heart
            color: action.labelColor
            activeColor: ClassicTheme.favorite
            active: action.heart && action.active
            size: 20
            onPopped: heartBurst.play()
        }
        HeartBoxIcon {
            id: heartBoxIcon
            anchors.verticalCenter: parent.verticalCenter
            visible: action.heartBox
            color: action.labelColor
            active: action.heartBox && action.active
            animateChanges: false
            size: 30
        }
        Item {
            anchors.verticalCenter: parent.verticalCenter
            visible: action.label !== ""
            width: action.centred ? labelText.implicitWidth
                                  : Math.max(labelText.implicitWidth, held.implicitWidth)
            height: labelText.implicitHeight
            Text {
                id: labelText
                text: action.label
                color: action.instant ? Theme.blend(action.labelColor, action.hoverLabelColor, action.hoverAmount)
                     : action.emphasized ? action.hoverLabelColor : action.labelColor
                font.pixelSize: action.labelSize
                font.weight: action.strong ? Font.Bold : Font.DemiBold
                Behavior on color { enabled: !action.instant; ColorAnimation { duration: 150 } }
            }
        }

        // The switch: the same colours as Settings while it is on.
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            visible: action.hasSwitch
            width: 38; height: 22
            radius: height / 2
            color: action.active ? ClassicTheme.switchOn : "transparent"
            border.width: 2
            border.color: action.active ? ClassicTheme.switchOn : ClassicTheme.switchOffLine
            Behavior on color { ColorAnimation { duration: 150 } }
            Behavior on border.color { ColorAnimation { duration: 150 } }

            Rectangle {
                width: 14; height: 14
                radius: height / 2
                anchors.verticalCenter: parent.verticalCenter
                x: action.active ? parent.width - width - 4 : 4
                color: action.active ? ClassicTheme.switchOnBg : ClassicTheme.switchOff
                Behavior on x { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                Behavior on color { ColorAnimation { duration: 150 } }
            }
        }
    }

    // Comic pop lines off the button's top-left corner as the heart fills.
    ComicBurst {
        id: heartBurst
        x: -4; y: -4
        z: 2
    }

    // The pad's ring.
    Rectangle {
        anchors.fill: parent
        anchors.margins: -6
        visible: action.focused
        radius: action.radius + 6
        color: "transparent"
        border.width: 3
        border.color: ClassicTheme.focusRing
    }

    MouseArea {
        id: actionArea
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: action.busy ? Qt.BusyCursor : action.available ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: if (action.available) action.triggered()
    }

    ToolTip.visible: action.tip !== "" && action.hovered
    ToolTip.delay: 400
    ToolTip.text: action.tip
}
