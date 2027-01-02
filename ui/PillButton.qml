import QtQuick
import Vortex

// The launcher's button: a pill with a word on it, and an icon before the word
// where there is one.
//
//   "plain"    every ordinary action, grey
//   "primary"  the one action a page or a dialog is there for, white
//   "danger"   the step that deletes something, red
Rectangle {
    id: button

    property string text: ""
    property string icon: ""           // a LineIcon name
    property bool iconFilled: false
    property color iconColor: button.ink
    // Drawn for a picture of its own (Steam's mark) in place of a line icon.
    property url picture
    // Any other mark, drawn before the word: the folder.
    property Component mark: null
    property string kind: "plain"
    // On, for a button that is a choice: Finished, a wishlisted game.
    property bool active: false
    // The pad is on it.
    property bool focused: false
    // Busy, the pill draws in to a circle round a spinner, and grows back round
    // its word when what it started has finished. `spins` is set on one that
    // ever does.
    property bool spins: false
    property bool busy: false
    property bool mouseInControl: true
    property real size: 44
    // A pill unless told otherwise: Theme.hoverRadius makes it a rounded rectangle.
    property real cornerRadius: button.height / 2
    // The words give way, not the button, past this.
    property real maxWidth: 0
    property real fontSize: button.size >= 50 ? 18 : button.size >= 42 ? 16 : 14

    readonly property bool hovered: area.containsMouse && button.mouseInControl && button.enabled && !button.busy
    readonly property bool emphasized: button.hovered || button.focused
    readonly property color ink: button.kind === "primary" ? Theme.textInverse
                               : button.active ? Theme.inkOnBlue
                               : Theme.textPrimary

    signal clicked()

    readonly property real sidePadding: Math.round(button.size * 0.95)
    readonly property real fullWidth:
        button.maxWidth > 0 ? Math.min(button.maxWidth, row.implicitWidth + button.sidePadding)
                            : row.implicitWidth + button.sidePadding
    implicitWidth: button.busy ? button.size : button.fullWidth
    Behavior on implicitWidth {
        enabled: button.spins
        NumberAnimation { duration: 380; easing.type: Easing.InOutCubic }
    }
    implicitHeight: button.size
    radius: button.cornerRadius
    opacity: button.enabled ? 1 : 0.45
    color: button.kind === "primary" ? (button.emphasized ? Theme.bgPressed : Theme.accent)
         : button.kind === "danger" ? (button.emphasized ? Theme.danger : Theme.dangerRest)
         : button.active ? Theme.blue
         : (button.emphasized ? Theme.pillHover : Theme.pillRest)
    // Only the pad's ring: the pointer lights the fill instead.
    border.width: button.focused ? 3 : 0
    border.color: button.kind === "primary" ? Theme.blue : Theme.focusRing
    Behavior on color { ColorAnimation { duration: 120 } }

    Accessible.role: Accessible.Button
    Accessible.name: button.text
    Accessible.onPressAction: if (!button.busy) button.clicked()

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 9
        // Gone before the edges reach it, back once they are clear of it.
        opacity: !button.spins || (!button.busy && button.width > button.fullWidth - 8) ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { enabled: button.spins; NumberAnimation { duration: 120 } }

        Loader {
            anchors.verticalCenter: parent.verticalCenter
            visible: button.mark !== null
            sourceComponent: button.mark
        }
        LineIcon {
            anchors.verticalCenter: parent.verticalCenter
            visible: button.icon !== ""
            name: button.icon
            size: button.fontSize + 3
            filled: button.iconFilled
            color: button.iconColor
        }
        Image {
            anchors.verticalCenter: parent.verticalCenter
            visible: button.picture.toString() !== ""
            source: button.picture
            width: button.fontSize + 4; height: button.fontSize + 4
            sourceSize: Qt.size(48, 48)
            fillMode: Image.PreserveAspectFit
            mipmap: true
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            visible: button.text !== ""
            text: button.text
            width: button.maxWidth > 0 ? Math.min(implicitWidth, button.maxWidth - button.sidePadding) : implicitWidth
            elide: Text.ElideRight
            color: button.ink
            font.pixelSize: button.fontSize
            font.weight: Font.Bold
        }
    }

    Loader {
        anchors.centerIn: parent
        active: button.spins
        sourceComponent: Swirling {
            width: button.size * 0.8; height: width
            opacity: button.busy && button.width < button.size + 12 ? 1 : 0
            visible: opacity > 0
            running: visible
            color: button.ink
            strokeWidth: 64
            Behavior on opacity { NumberAnimation { duration: 160 } }
        }
    }

    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: if (!button.busy) button.clicked()
    }
}
