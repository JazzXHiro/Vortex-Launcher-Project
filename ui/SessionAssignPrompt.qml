import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts
import Vortex

// "javaw.exe ran for 1h 20m -- which game was it?"
//
// VortexTray.exe tracks a game a launcher left running after it closed even
// when it cannot tell which library game that was (two Minecraft launchers on
// one Java, say). It guesses nothing: the session waits in
// unassigned_sessions.txt and this asks, one at a time, the next time the
// launcher is open. Bottom left, so it never sits on the launch notice.
//
// A Popup for the same reason as LaunchToast: details pages are Popups too.
Popup {
    id: prompt

    property var api: null
    // Held back while something modal (the first-run wizard) is up.
    property bool suppressed: false

    readonly property var sessions: api ? api.unassignedSessions : []
    readonly property var current: sessions.length > 0 ? sessions[0] : null
    readonly property int edgeMargin: 28

    parent: Overlay.overlay
    x: edgeMargin
    y: parent ? parent.height - height - edgeMargin : 0
    width: 420
    height: card.implicitHeight
    padding: 0
    z: 9999

    modal: false
    dim: false
    focus: false
    closePolicy: Popup.NoAutoClose
    background: null

    visible: !!current && !suppressed

    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 220; easing.type: Easing.OutCubic }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; to: 0; duration: 180; easing.type: Easing.InCubic }
    }

    contentItem: Item {
        implicitHeight: card.implicitHeight

        MultiEffect {
            source: card
            anchors.fill: card
            shadowEnabled: true
            shadowColor: "#000000"
            shadowOpacity: 0.55
            shadowBlur: 0.9
            shadowVerticalOffset: 6
            autoPaddingEnabled: true
        }

        Rectangle {
            id: card
            width: parent.width
            implicitHeight: body.implicitHeight + 40
            radius: 18
            color: Qt.rgba(0.05, 0.05, 0.07, 0.82)
            border.color: Qt.rgba(1, 1, 1, 0.22)
            border.width: 1

            ColumnLayout {
                id: body
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 20
                spacing: 10

                Text {
                    text: prompt.sessions.length > 1
                          ? "WHILE VORTEX WAS CLOSED  ·  1 OF " + prompt.sessions.length
                          : "WHILE VORTEX WAS CLOSED"
                    color: Qt.rgba(1, 1, 1, 0.7)
                    font.pixelSize: 11; font.bold: true; font.letterSpacing: 2
                }

                Text {
                    Layout.fillWidth: true
                    text: prompt.current
                          ? prompt.current.exe + " ran for " + prompt.current.duration
                            + " (" + prompt.current.when + "). Which game was it?"
                          : ""
                    color: Theme.textPrimary
                    font.pixelSize: 15
                    wrapMode: Text.WordWrap
                }

                Flow {
                    Layout.fillWidth: true
                    Layout.topMargin: 4
                    spacing: 8

                    Repeater {
                        model: prompt.current ? prompt.current.candidates : []

                        delegate: Button {
                            id: choice
                            required property var modelData

                            text: choice.modelData.name
                            padding: 0
                            implicitHeight: 34
                            implicitWidth: Math.min(360, label.implicitWidth + 32)

                            HoverHandler { cursorShape: Qt.PointingHandCursor }

                            background: Rectangle {
                                radius: height / 2
                                color: choice.hovered ? Theme.accent : Qt.rgba(1, 1, 1, 0.12)
                                border.color: Qt.rgba(1, 1, 1, 0.3)
                                border.width: 1
                                Behavior on color { ColorAnimation { duration: 120 } }
                            }
                            contentItem: Text {
                                id: label
                                text: choice.text
                                color: choice.hovered ? Theme.textInverse : Theme.textPrimary
                                font.pixelSize: 13; font.bold: true
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                                elide: Text.ElideRight
                            }

                            onClicked: if (prompt.api) prompt.api.assignSession(0, choice.modelData.key)
                        }
                    }

                    Button {
                        id: noneButton
                        text: "None of these"
                        padding: 0
                        implicitHeight: 34
                        implicitWidth: noneLabel.implicitWidth + 32

                        HoverHandler { cursorShape: Qt.PointingHandCursor }

                        background: Rectangle {
                            radius: height / 2
                            color: noneButton.hovered ? Qt.rgba(1, 1, 1, 0.12) : "transparent"
                            border.color: Qt.rgba(1, 1, 1, 0.22)
                            border.width: 1
                        }
                        contentItem: Text {
                            id: noneLabel
                            text: noneButton.text
                            color: Theme.textMuted
                            font.pixelSize: 13
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }

                        onClicked: if (prompt.api) prompt.api.assignSession(0, "")
                    }
                }
            }
        }
    }
}
