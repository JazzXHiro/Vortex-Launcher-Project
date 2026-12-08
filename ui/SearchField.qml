import QtQuick
import QtQuick.Controls
import Vortex

// The pill-shaped search box shared by the top bar's library filter and the
// Browse tab. Shaped like the tab and filter pills it sits beside, so it reads
// as one more control in the row rather than a form field dropped into it.
//
// The pad's Y puts the caret here (and takes it out again), but the typing
// itself is the keyboard's: the controller has no text entry, and the pad
// keeps steering the grid underneath while this holds the query.
Rectangle {
    id: field

    property alias text: input.text
    property alias placeholderText: placeholder.text
    property int fontSize: 13

    // Enter. Browse uses it to search now instead of waiting out the debounce.
    signal accepted()

    function focusField() {
        input.forceActiveFocus()
        input.selectAll()
    }

    function clear() {
        input.text = ""
    }

    // Holding the caret, and letting go of it, for the pad's Y and B.
    readonly property bool editing: input.activeFocus
    function release() {
        input.focus = false
    }

    readonly property bool hovered: hoverArea.containsMouse

    // The controller button that puts the caret here, drawn at the right end
    // while the pad is in control and the box is empty and idle.
    property string padButton: ""
    property bool padShown: false

    implicitWidth: 260
    implicitHeight: 35
    radius: height / 2
    color: input.activeFocus ? Theme.bgEmphasis : (field.hovered ? Theme.bgEmphasis : Theme.bgRaised)
    border.width: input.activeFocus ? 2 : 1
    border.color: input.activeFocus ? Theme.focusRing
                                    : (field.hovered ? Theme.borderStrong : Theme.borderControl)

    Behavior on color { ColorAnimation { duration: 150 } }

    // Under the input, so a click anywhere on the pill -- the icon, the
    // padding -- lands the caret rather than doing nothing.
    MouseArea {
        id: hoverArea
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.IBeamCursor
        onClicked: input.forceActiveFocus()
    }

    // TextInput keeps the keyboard until something else asks for it, and the
    // launcher's MouseAreas never do, so a click elsewhere left the caret
    // here. This sits above the whole window and only watches: a press
    // outside the pill lets go of the keyboard, and the click still lands on
    // whatever was under it.
    Item {
        parent: field.Window.contentItem
        anchors.fill: parent
        z: 1000000
        enabled: input.activeFocus

        PointHandler {
            acceptedButtons: Qt.AllButtons
            onActiveChanged: {
                if (!active)
                    return
                const p = field.mapFromItem(null, point.scenePressPosition)
                if (!field.contains(p))
                    input.focus = false
            }
        }
    }

    Text {
        id: icon
        anchors { left: parent.left; leftMargin: 14; verticalCenter: parent.verticalCenter }
        // Segoe's own search glyph, the same font GameDetails uses for its
        // folder icons; MDL2 shares the codepoint on Windows 10.
        text: String.fromCharCode(0xE721)
        font.family: Qt.fontFamilies().indexOf("Segoe Fluent Icons") >= 0
                     ? "Segoe Fluent Icons" : "Segoe MDL2 Assets"
        font.pixelSize: field.fontSize
        color: input.activeFocus ? Theme.textBody : Theme.textMuted
    }

    TextInput {
        id: input
        anchors {
            left: icon.right; leftMargin: 10
            right: clearButton.visible ? clearButton.left : parent.right
            rightMargin: clearButton.visible ? 6 : 16
            verticalCenter: parent.verticalCenter
        }
        clip: true
        color: Theme.textPrimary
        selectionColor: Theme.accent
        selectedTextColor: Theme.textInverse
        font.pixelSize: field.fontSize
        selectByMouse: true

        onAccepted: field.accepted()

        // Esc empties the box first and lets go of the keyboard second, so
        // two presses always get you back to where you were.
        Keys.onEscapePressed: (event) => {
            if (input.text !== "")
                input.text = ""
            else
                input.focus = false
            event.accepted = true
        }

        Text {
            id: placeholder
            anchors.fill: parent
            verticalAlignment: Text.AlignVCenter
            visible: input.text === ""
            color: Theme.textFaint
            font.pixelSize: field.fontSize
            elide: Text.ElideRight
        }
    }

    PadGlyph {
        anchors { right: parent.right; rightMargin: 7; verticalCenter: parent.verticalCenter }
        button: field.padButton !== "" ? field.padButton : "Y"
        size: Math.min(24, field.height - 12)
        visible: field.padButton !== "" && field.padShown && input.text === "" && !input.activeFocus
    }

    Rectangle {
        id: clearButton
        readonly property bool hovered: clearArea.containsMouse

        anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter }
        width: parent.height - 12; height: width; radius: width / 2
        visible: input.text !== ""
        color: clearButton.hovered ? Theme.bgActive : "transparent"

        Text {
            anchors.centerIn: parent
            text: "✕"
            font.pixelSize: field.fontSize - 2
            color: clearButton.hovered ? Theme.textPrimary : Theme.textMuted
        }

        MouseArea {
            id: clearArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: {
                input.text = ""
                input.forceActiveFocus()
            }
        }
    }
}
