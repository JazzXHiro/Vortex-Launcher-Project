import QtQuick
import Vortex

// Close, in the top right corner of the previous game page. Mouse only: the
// pad has Back for this.
Rectangle {
    id: button
    property bool mouseInControl: true
    signal triggered()

    readonly property bool emphasized: area.containsMouse && button.mouseInControl

    width: 44; height: 44; radius: 8
    color: button.emphasized ? ClassicTheme.buttonHover : Qt.alpha(ClassicTheme.bgPanel, 0.78)
    Behavior on color { ColorAnimation { duration: 150 } }

    Accessible.role: Accessible.Button
    Accessible.name: "Close"
    Accessible.onPressAction: button.triggered()

    // White X, decoded at twice the drawn size.
    Image {
        anchors.centerIn: parent
        width: 20; height: 20
        source: "assets/close.png"
        sourceSize.width: 40
        sourceSize.height: 40
        fillMode: Image.PreserveAspectFit
        smooth: true
    }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: button.triggered()
    }
}
