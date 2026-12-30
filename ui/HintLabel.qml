import QtQuick
import QtQuick.Controls
import Vortex

// What a button with only an icon does, once the pointer has rested on it.
// Drawn like the title under the pointer (cursorTitle in main.qml), and just
// below the button unless it is placed elsewhere.
ToolTip {
    id: hint

    delay: 500
    x: parent ? Math.round((parent.width - hint.implicitWidth) / 2) : 0
    y: parent ? parent.height + 8 : 0
    margins: 8
    topPadding: 5; bottomPadding: 5
    leftPadding: 10; rightPadding: 10

    contentItem: Text {
        text: hint.text
        color: Theme.textPrimary
        font.pixelSize: 13; font.weight: Font.DemiBold
    }
    background: Rectangle {
        radius: 6
        color: Theme.overlayStrong
        border.width: 1
        border.color: Theme.borderStrong
    }
}
