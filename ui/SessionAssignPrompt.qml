pragma ComponentBehavior: Bound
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
            radius: 14
            color: Theme.bgPop
            border.color: Theme.popBorder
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
                          ? "While Vortex was closed (1 of " + prompt.sessions.length + ")"
                          : "While Vortex was closed"
                    color: Theme.textPrimary
                    font.pixelSize: 19; font.weight: Font.Bold
                }

                Text {
                    Layout.fillWidth: true
                    text: prompt.current
                          ? prompt.current.exe + " ran for " + prompt.current.duration
                            + " (" + prompt.current.when + "). Which game was it?"
                          : ""
                    color: Theme.textSecondary
                    font.pixelSize: 16
                    wrapMode: Text.WordWrap
                }

                Flow {
                    Layout.fillWidth: true
                    Layout.topMargin: 4
                    spacing: 8

                    Repeater {
                        model: prompt.current ? prompt.current.candidates : []

                        delegate: PillButton {
                            required property var modelData
                            text: modelData.name
                            size: 40
                            maxWidth: 380
                            onClicked: if (prompt.api) prompt.api.assignSession(0, modelData.key)
                        }
                    }

                    PillButton {
                        text: "None of these"
                        size: 40
                        onClicked: if (prompt.api) prompt.api.assignSession(0, "")
                    }
                }
            }
        }
    }
}
