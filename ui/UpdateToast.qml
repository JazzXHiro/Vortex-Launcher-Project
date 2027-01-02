pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts
import Vortex

// The update's notice, bottom right: the launch notice's card and cat
// (LaunchToast.qml), saying that there is a new version, how its download is
// getting on, that it is ready to go in, and afterwards that it is in.
//
// Everything it says comes from UpdateManager (ui/update_manager.cpp). It gives
// way to the launch notice, which has the same corner.
Popup {
    id: toast

    property var updates: null
    property var api: null
    // Held back: the first-run setup, the mood picker or the scan is up, or the
    // launch notice is in this corner, or a trailer has the whole window.
    property bool suppressed: false
    property bool reducedMotion: false

    // The user asked to see what the notice is about.
    signal promptRequested()
    signal notesRequested()

    readonly property string phase: toast.updates ? toast.updates.phase : "idle"
    // The version whose notice has had its time on screen.
    property string seen: ""
    // Which of the cards it is, "" for none.
    readonly property string mode: {
        if (!toast.updates)
            return ""
        switch (toast.phase) {
        case "downloading":
        case "verifying":
        case "closing":
        case "failed":
            return toast.phase
        case "ready":
            return toast.updates.installsOnClose ? "" : "ready"
        }
        if (toast.updates.updatedTo !== "")
            return "updated"
        return toast.phase === "available" && toast.updates.announce
               && toast.seen !== toast.updates.version ? "available" : ""
    }
    // What it shows while it fades out, once `mode` has already moved on.
    property string shownMode: ""
    onModeChanged: if (toast.mode !== "") toast.shownMode = toast.mode
    Component.onCompleted: if (toast.mode !== "") toast.shownMode = toast.mode

    readonly property bool clickable: toast.shownMode === "available" || toast.shownMode === "updated"
    readonly property bool downloading: toast.shownMode === "downloading"
    readonly property bool epicBusy: !!toast.api && !!toast.api.epicInstalls
                                     && Object.keys(toast.api.epicInstalls).length > 0

    readonly property int edgeMargin: 28
    readonly property int catSize: 88
    readonly property int catOverlap: 12
    property real slide: 0

    function megabytes(bytes) {
        return bytes >= 1e9 ? (bytes / 1e9).toFixed(1) + " GB" : Math.round(bytes / 1e6) + " MB"
    }
    function act() {
        if (toast.shownMode === "available")
            toast.promptRequested()
        else if (toast.shownMode === "updated")
            toast.notesRequested()
    }

    parent: Overlay.overlay
    x: parent ? parent.width - width - edgeMargin : 0
    y: parent ? parent.height - height - edgeMargin : 0
    width: parent ? Math.min(400, parent.width - 2 * edgeMargin) : 400
    height: card.implicitHeight
    padding: 0
    z: 9998

    modal: false
    dim: false
    focus: false
    closePolicy: Popup.NoAutoClose
    background: null

    visible: toast.mode !== "" && !toast.suppressed

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 220; easing.type: Easing.OutCubic }
            NumberAnimation {
                property: "slide"; from: toast.reducedMotion ? 0 : 80; to: 0
                duration: 420; easing.type: Easing.OutBack
            }
        }
    }
    exit: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; to: 0; duration: 260; easing.type: Easing.InCubic }
            NumberAnimation {
                property: "slide"; to: toast.reducedMotion ? 0 : 40
                duration: 260; easing.type: Easing.InCubic
            }
        }
    }

    // Long enough to notice and to reach; the pointer on it holds it. The
    // update stays on offer in Settings, and the notice is back next start.
    Timer {
        interval: 15000
        running: toast.visible && !hover.hovered
                 && (toast.mode === "available" || toast.mode === "updated")
        onTriggered: {
            if (toast.mode === "updated")
                toast.updates.dismiss()
            else
                toast.seen = toast.updates.version
        }
    }

    contentItem: Item {
        implicitHeight: card.implicitHeight
        transform: Translate { x: toast.slide }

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
            implicitHeight: body.implicitHeight + 24
            radius: 14
            color: Theme.bgPop
            border.color: Theme.popBorder
            border.width: 1

            Accessible.role: Accessible.AlertMessage
            Accessible.name: statusLabel.text + ". " + titleLabel.text
                             + (detailLabel.visible ? ". " + detailLabel.text : "")
            Accessible.onPressAction: if (toast.clickable) toast.act()

            HoverHandler { id: hover }

            MouseArea {
                anchors.fill: parent
                enabled: toast.clickable
                hoverEnabled: true
                cursorShape: toast.clickable ? Qt.PointingHandCursor : Qt.ArrowCursor
                onClicked: toast.act()
            }

            ColumnLayout {
                id: body
                x: 12
                y: 12
                width: parent.width - 24
                spacing: 12

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 16

                    // Where the launch notice has the game's cover.
                    Rectangle {
                        id: badge
                        Layout.preferredWidth: 51
                        Layout.preferredHeight: 76
                        Layout.alignment: Qt.AlignTop
                        radius: Theme.hoverRadius
                        color: Theme.bgRaised

                        LineIcon {
                            anchors.centerIn: parent
                            size: 26
                            name: toast.shownMode === "failed" ? "alert"
                                : toast.shownMode === "updated" || toast.shownMode === "ready" ? "check"
                                : "download"
                            color: toast.shownMode === "failed" ? Theme.caution
                                 : toast.shownMode === "updated" ? Theme.positiveText : Theme.blueText
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumHeight: 76
                        spacing: 4

                        Item { Layout.fillHeight: true }
                        Text {
                            id: statusLabel
                            Layout.fillWidth: true
                            Layout.rightMargin: closeButton.visible ? 32 : 0
                            text: {
                                switch (toast.shownMode) {
                                case "available":   return "Update available"
                                case "downloading": return toast.updates && toast.updates.reconnecting
                                                           ? "Connection lost. Trying again…" : "Downloading"
                                case "verifying":   return "Checking the download…"
                                case "ready":       return "Ready to install"
                                case "closing":     return "Closing to update…"
                                case "updated":     return "Updated"
                                case "failed":      return "The update didn't finish"
                                }
                                return ""
                            }
                            color: Theme.textSecondary
                            font.pixelSize: 15
                            wrapMode: Text.WordWrap
                        }
                        Text {
                            id: titleLabel
                            Layout.fillWidth: true
                            Layout.rightMargin: closeButton.visible ? 32 : 0
                            text: {
                                if (!toast.updates)
                                    return ""
                                const to = toast.shownMode === "updated" ? toast.updates.updatedTo
                                                                         : toast.updates.version
                                return to !== "" ? "Vortex " + to : "Vortex"
                            }
                            color: Theme.textPrimary
                            font.pixelSize: 19
                            font.bold: true
                            elide: Text.ElideRight
                        }
                        Text {
                            id: detailLabel
                            Layout.fillWidth: true
                            visible: text !== ""
                            text: {
                                if (!toast.updates)
                                    return ""
                                switch (toast.shownMode) {
                                case "available": return "Click to see what's new."
                                case "updated":   return toast.updates.updatedNotes !== ""
                                                         ? "Click to see what's new." : ""
                                case "failed":    return toast.updates.error
                                }
                                return ""
                            }
                            color: Theme.textSecondary
                            font.pixelSize: 14
                            wrapMode: Text.WordWrap
                        }
                        Item { Layout.fillHeight: true }
                    }
                }

                // How far the download has got: figures, then the bar.
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: 4
                    Layout.rightMargin: 4
                    visible: toast.shownMode === "downloading" || toast.shownMode === "verifying"
                    spacing: 8

                    RowLayout {
                        Layout.fillWidth: true
                        Text {
                            Layout.fillWidth: true
                            text: toast.updates
                                  ? toast.megabytes(toast.updates.received) + " of "
                                    + toast.megabytes(toast.updates.downloadSize) : ""
                            color: Theme.textSecondary
                            font.pixelSize: 14
                        }
                        Text {
                            text: toast.updates ? Math.floor(toast.updates.progress * 100) + "%" : ""
                            color: Theme.textPrimary
                            font.pixelSize: 14
                            font.weight: Font.Bold
                        }
                    }
                    UpdateBar {
                        Layout.fillWidth: true
                        value: toast.updates ? toast.updates.progress : 0
                        shining: toast.visible && !(toast.updates && toast.updates.reconnecting)
                        reducedMotion: toast.reducedMotion
                    }
                }

                Text {
                    Layout.fillWidth: true
                    Layout.leftMargin: 4
                    Layout.rightMargin: 4
                    visible: toast.shownMode === "ready"
                    text: "Later installs it when you close Vortex."
                          + (toast.epicBusy ? " Epic downloads pause, and can be resumed after." : "")
                    color: Theme.textSecondary
                    font.pixelSize: 14
                    wrapMode: Text.WordWrap
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.bottomMargin: 4
                    Layout.leftMargin: 4
                    Layout.rightMargin: 4
                    visible: toast.shownMode === "ready" || toast.shownMode === "failed"
                             || toast.shownMode === "downloading"
                    spacing: 8

                    Item { Layout.fillWidth: true }
                    PillButton {
                        id: quietButton
                        visible: toast.shownMode !== ""
                        cornerRadius: Theme.hoverRadius
                        size: 40
                        text: toast.shownMode === "ready" ? "Later"
                            : toast.shownMode === "failed" ? "Close" : "Cancel"
                        onClicked: {
                            if (toast.mode === "ready") toast.updates.later()
                            else if (toast.mode === "failed") toast.updates.dismiss()
                            else if (toast.mode === "downloading") toast.updates.cancel()
                        }
                    }
                    PillButton {
                        id: mainButton
                        visible: toast.shownMode === "ready" || toast.shownMode === "failed"
                        kind: "primary"
                        cornerRadius: Theme.hoverRadius
                        size: 40
                        text: toast.shownMode === "ready" ? "Restart now" : "Try again"
                        onClicked: {
                            if (toast.mode === "ready") toast.updates.restartNow()
                            else if (toast.mode === "failed") toast.updates.retry()
                        }
                    }
                }
            }

            // Puts the notice away without opening anything.
            Rectangle {
                id: closeButton
                visible: toast.clickable
                anchors { top: parent.top; right: parent.right; margins: 8 }
                width: 32; height: 32
                radius: Theme.hoverRadius
                color: closeArea.containsMouse ? Theme.popHover : "transparent"
                Accessible.role: Accessible.Button
                Accessible.name: "Dismiss"
                Accessible.onPressAction: closeArea.put()
                LineIcon { anchors.centerIn: parent; name: "close"; size: 14; color: Theme.textSecondary }
                MouseArea {
                    id: closeArea
                    function put() {
                        if (toast.mode === "updated") toast.updates.dismiss()
                        else if (toast.mode === "available") toast.seen = toast.updates.version
                    }
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: closeArea.put()
                }
            }
        }

        // The cat, on the card's top edge above the badge, as on the launch
        // notice. Outside the popup's bounds on purpose.
        AnimatedSprite {
            width: toast.catSize
            height: toast.catSize
            x: 12 + badge.width / 2 - width / 2
            y: -height + toast.catOverlap
            source: "assets/launch_cat.png"
            frameWidth: 200
            frameHeight: 200
            frameCount: 33
            frameRate: 50
            loops: AnimatedSprite.Infinite
            interpolate: false
            smooth: true
            running: toast.visible && !toast.reducedMotion
        }
    }
}
