pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Vortex

// What the update's notice opens: what is new in it, and whether to have it.
// After an update the same window shows the notes again, with only Close.
Popup {
    id: prompt

    property var updates: null
    // The notes of the version just installed, rather than of one on offer.
    property bool afterwards: false
    property bool mouseInControl: true
    property bool padInControl: false

    property bool never: false
    // Tab, the arrows and the pad all walk these.
    readonly property var stops: prompt.afterwards ? ["close"] : ["never", "ignore", "install"]
    property int stop: 0
    // The ring: only once the keyboard or the pad has been used.
    property bool ringShown: false
    readonly property string focusedStop: prompt.ringShown || prompt.padInControl
                                          ? (prompt.stops[prompt.stop] || "") : ""

    readonly property string version: !prompt.updates ? ""
                                      : prompt.afterwards ? prompt.updates.updatedTo : prompt.updates.version
    // Kept while it is up: dismissing the notice clears the bridge's copy.
    property string shownVersion: ""
    property string shownNotes: ""

    function show(after) {
        prompt.afterwards = after
        prompt.never = false
        prompt.stop = after ? 0 : 2
        prompt.ringShown = false
        prompt.shownVersion = prompt.version
        prompt.shownNotes = after ? prompt.updates.updatedNotes : prompt.updates.notes
        notesView.contentY = 0
        prompt.open()
        if (after)
            prompt.updates.dismiss()
    }
    function navigate(direction) {
        prompt.ringShown = true
        if (direction === "up" || direction === "down") {
            const by = notesView.height * 0.6 * (direction === "up" ? -1 : 1)
            const most = Math.max(0, notesView.contentHeight - notesView.height)
            scroll.to = Math.max(0, Math.min(most, notesView.contentY + by))
            scroll.restart()
            return
        }
        const n = prompt.stops.length
        prompt.stop = (prompt.stop + (direction === "left" ? n - 1 : 1)) % n
    }
    function activate(stop) {
        // A second click, or a press as it closes, has nothing left to do.
        if (!prompt.opened)
            return
        switch (stop) {
        case "never":
            prompt.never = !prompt.never
            return
        case "ignore":
            prompt.updates.ignore(prompt.never)
            break
        case "install":
            prompt.updates.install()
            break
        }
        prompt.close()
    }
    function accept() { prompt.activate(prompt.stops[prompt.stop]) }
    // Out by Esc or B: ignored for now, whatever the tick.
    function back() {
        if (!prompt.opened)
            return
        if (!prompt.afterwards)
            prompt.updates.ignore(false)
        prompt.close()
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(560, (parent ? parent.width : 560) - 48)
    height: Math.min(implicitHeight, (parent ? parent.height : 720) - 48)
    padding: 24
    z: 9999

    modal: true
    dim: true
    focus: true
    // Only by its buttons, Esc or B: a stray click beside it is no answer.
    closePolicy: Popup.NoAutoClose

    Overlay.modal: Rectangle { color: Theme.scrim }

    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 180; easing.type: Easing.OutCubic } }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: 140; easing.type: Easing.InCubic } }

    background: Rectangle {
        radius: 14
        color: Theme.bgPop
        border.color: Theme.popBorder
        border.width: 1
    }

    contentItem: ColumnLayout {
        id: page
        spacing: 16
        focus: true

        Keys.onPressed: (event) => {
            switch (event.key) {
            case Qt.Key_Escape: prompt.back(); break
            case Qt.Key_Return:
            case Qt.Key_Enter:
            case Qt.Key_Space:
                if (event.isAutoRepeat) break
                if (prompt.ringShown || event.key !== Qt.Key_Space) prompt.accept()
                break
            case Qt.Key_Tab:
            case Qt.Key_Right:   prompt.navigate("right"); break
            case Qt.Key_Backtab:
            case Qt.Key_Left:    prompt.navigate("left"); break
            case Qt.Key_Up:
            case Qt.Key_PageUp:   prompt.navigate("up"); break
            case Qt.Key_Down:
            case Qt.Key_PageDown: prompt.navigate("down"); break
            default: return
            }
            event.accepted = true
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 4
            Text {
                Layout.fillWidth: true
                text: prompt.afterwards ? "What's new in Vortex " + prompt.shownVersion
                                        : "Vortex " + prompt.shownVersion + " is available"
                color: Theme.textPrimary
                font.pixelSize: 24
                font.weight: Font.Bold
                wrapMode: Text.WordWrap
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
            Text {
                Layout.fillWidth: true
                visible: !prompt.afterwards
                text: "You have " + Qt.application.version + ". The download is "
                      + Math.round((prompt.updates ? prompt.updates.downloadSize : 0) / 1e6) + " MB."
                color: Theme.textSecondary
                font.pixelSize: 15
                wrapMode: Text.WordWrap
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 72
            Layout.preferredHeight: Math.min(320, Math.max(72, Math.ceil(notesText.implicitHeight) + 33))
            radius: Theme.hoverRadius
            color: Theme.bgSunken

            Flickable {
                id: notesView
                anchors { fill: parent; margins: 16; rightMargin: 4 }
                contentWidth: width
                contentHeight: notesText.implicitHeight
                boundsBehavior: Flickable.StopAtBounds
                clip: true
                ScrollBar.vertical: VortexScrollBar { }

                NumberAnimation {
                    id: scroll
                    target: notesView
                    property: "contentY"
                    duration: 180
                    easing.type: Easing.OutCubic
                }

                Text {
                    id: notesText
                    width: notesView.width - 16
                    text: prompt.shownNotes !== "" ? prompt.shownNotes : "No release notes for this version."
                    textFormat: Text.MarkdownText
                    color: Theme.textBody
                    linkColor: Theme.link
                    font.pixelSize: 15
                    lineHeight: 1.15
                    wrapMode: Text.WordWrap
                    onLinkActivated: (link) => {
                        if (link.startsWith("https://"))
                            Qt.openUrlExternally(link)
                    }
                    HoverHandler {
                        enabled: notesText.hoveredLink !== ""
                        cursorShape: Qt.PointingHandCursor
                    }
                }
            }
        }

        // Only for this version: a newer one is announced again.
        Item {
            Layout.fillWidth: true
            implicitHeight: Math.max(36, neverLabel.implicitHeight + 12)
            visible: !prompt.afterwards
            Accessible.role: Accessible.CheckBox
            Accessible.name: neverLabel.text
            Accessible.checked: prompt.never
            Accessible.onPressAction: prompt.activate("never")

            Rectangle {
                anchors { fill: parent; leftMargin: -8; rightMargin: -8 }
                radius: Theme.hoverRadius
                color: neverArea.containsMouse && prompt.mouseInControl ? Theme.popHover : "transparent"
                border.width: prompt.focusedStop === "never" ? 3 : 0
                border.color: Theme.focusRing
            }
            Rectangle {
                id: tick
                anchors.verticalCenter: parent.verticalCenter
                width: 20; height: 20; radius: 5
                color: prompt.never ? Theme.blue : Theme.bgInput
                border.width: prompt.never ? 0 : 1
                border.color: Theme.inputBorder
                Behavior on color { ColorAnimation { duration: 120 } }
                LineIcon {
                    anchors.centerIn: parent
                    name: "check"; size: 14; weight: 3.4
                    color: Theme.inkOnBlue
                    visible: prompt.never
                }
            }
            Text {
                id: neverLabel
                anchors {
                    left: tick.right; leftMargin: 12; right: parent.right
                    verticalCenter: parent.verticalCenter
                }
                text: "Don't show this again for " + prompt.shownVersion
                color: Theme.textBody
                font.pixelSize: 15
                wrapMode: Text.WordWrap
            }
            MouseArea {
                id: neverArea
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: prompt.activate("never")
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Item { Layout.fillWidth: true }
            PillButton {
                visible: !prompt.afterwards
                cornerRadius: Theme.hoverRadius
                text: "Ignore"
                focused: prompt.focusedStop === "ignore"
                mouseInControl: prompt.mouseInControl
                onClicked: prompt.activate("ignore")
            }
            PillButton {
                visible: !prompt.afterwards
                kind: "primary"
                cornerRadius: Theme.hoverRadius
                text: "Install"
                focused: prompt.focusedStop === "install"
                mouseInControl: prompt.mouseInControl
                onClicked: prompt.activate("install")
            }
            PillButton {
                visible: prompt.afterwards
                kind: "primary"
                cornerRadius: Theme.hoverRadius
                text: "Close"
                focused: prompt.focusedStop === "close"
                mouseInControl: prompt.mouseInControl
                onClicked: prompt.activate("close")
            }
        }
    }
}
