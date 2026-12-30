pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Vortex

// The launcher's own "install to" step, standing in for Steam's dialog.
//
// Lists Steam's libraries with their free space, the default one starred and
// selected, and hands the choice to VortexBridge::installSteamGameTo(), which
// passes it to the running Steam client -- so Steam never comes to the front.
// When that route is unavailable (Steam closed, or its internals not what we
// expect) Install opens Steam's own dialog instead and says so up front.
//
// With a single library there is nothing to choose and the install starts
// straight away.
//
// Epic games use the same picker (openForEpic): the drives are every fixed
// disk, each with an "Epic Games" folder at its root, and the choice goes to
// VortexBridge::installEpicGameTo(), which installs through Legendary. With
// no Legendary, or for a game only Ubisoft/EA can install, Install opens the
// Epic Games Launcher's own dialog instead and says so up front.
Item {
    id: picker

    property var api: vortexApi

    property int appid: 0
    // "Steam" or "Epic": whose drives are listed and who installs.
    property string store: "Steam"
    property string epicAppName: ""
    property string epicThirdParty: ""
    property string gameName: ""
    property string coverSource: ""

    property var libraries: []
    property bool loading: false
    property bool clientRoute: true
    property int selected: -1      // index into libraries

    readonly property bool visibleNow: popup.visible

    function openFor(appid, name, cover) {
        if (!picker.api || appid <= 0)
            return
        picker.store = "Steam"
        picker.appid = appid
        picker.gameName = name || ""
        picker.coverSource = cover || ""
        picker.libraries = []
        picker.selected = -1
        picker.loading = true
        popup.open()
        picker.api.requestSteamLibraries()
    }

    function openForEpic(appName, name, cover, thirdParty) {
        if (!picker.api || !appName)
            return
        picker.store = "Epic"
        picker.epicAppName = appName
        picker.epicThirdParty = thirdParty || ""
        picker.gameName = name || ""
        picker.coverSource = cover || ""
        picker.libraries = []
        picker.selected = -1
        // Legendary installs into a drive; without it, or for a game only a
        // third-party store can install, the Epic launcher's dialog does.
        picker.clientRoute = picker.api.legendaryAvailable && picker.epicThirdParty === ""
        picker.loading = picker.clientRoute
        popup.open()
        if (picker.clientRoute)
            picker.api.requestEpicDrives()
        else
            picker.api.logEpic("EpicInstall", "picker for " + picker.gameName + ": "
                               + (picker.epicThirdParty !== ""
                                  ? "installs through " + picker.epicThirdParty
                                  : "Legendary missing") + " -- Install opens the Epic launcher")
    }

    function close() { popup.close() }

    function install() {
        if (picker.loading || !picker.api)
            return
        if (picker.store === "Epic") {
            if (!picker.clientRoute || picker.selected < 0) {
                picker.api.installEpicGameViaLauncher(picker.epicAppName)
            } else {
                const drive = picker.libraries[picker.selected]
                picker.api.installEpicGameTo(picker.epicAppName, drive.path)
            }
            popup.close()
            return
        }
        if (!picker.clientRoute || picker.selected < 0) {
            picker.api.installSteamGame(picker.appid)       // Steam's own dialog
        } else {
            const lib = picker.libraries[picker.selected]
            picker.api.installSteamGameTo(picker.appid, lib.folderIndex)
        }
        popup.close()
    }

    // Controller: up/down through the drives, A installs, B cancels.
    function navigate(direction) {
        if (picker.libraries.length === 0)
            return
        if (direction === "up")
            picker.selected = Math.max(0, picker.selected - 1)
        else if (direction === "down")
            picker.selected = Math.min(picker.libraries.length - 1, picker.selected + 1)
    }
    function accept() { picker.install() }

    function formatBytes(bytes) {
        const gb = bytes / (1024 * 1024 * 1024)
        if (gb >= 1000)
            return (gb / 1024).toFixed(2) + " TB"
        return gb.toFixed(2) + " GB"
    }

    Connections {
        target: picker.api
        function onEpicDrivesReady(drives) {
            if (!popup.visible || picker.store !== "Epic")
                return
            picker.libraries = drives
            picker.loading = false
            let pick = 0
            for (let i = 0; i < drives.length; ++i) {
                if (drives[i].isDefault) { pick = i; break }
            }
            picker.selected = drives.length > 0 ? pick : -1
        }
        function onSteamLibrariesReady(libraries, clientRoute) {
            if (!popup.visible || picker.store !== "Steam")
                return
            picker.libraries = libraries
            picker.clientRoute = clientRoute
            picker.loading = false
            let pick = 0
            for (let i = 0; i < libraries.length; ++i) {
                if (libraries[i].isDefault) { pick = i; break }
            }
            picker.selected = libraries.length > 0 ? pick : -1
            // Nothing to choose between.
            if (libraries.length === 1 && clientRoute)
                picker.install()
        }
    }

    Popup {
        id: popup
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(560, (parent ? parent.width : 560) - 48)
        z: 90
        modal: true
        dim: true
        padding: 28
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

        Overlay.modal: Rectangle { color: Theme.scrim }

        background: Rectangle {
            color: Theme.bgPop
            radius: 14
            border.color: Theme.popBorder
            border.width: 1
        }

        contentItem: Column {
            spacing: 18

            // The game, by its cover and name.
            Row {
                spacing: 18
                Rectangle {
                    id: coverFrame
                    width: 64; height: 96; radius: 8
                    color: Theme.bgRaised
                    layer.enabled: true
                    layer.smooth: true
                    layer.effect: RoundedCorners { radius: coverFrame.radius }
                    Image {
                        anchors.fill: parent
                        source: picker.coverSource
                        fillMode: Image.PreserveAspectCrop
                        asynchronous: true
                        sourceSize.width: 160
                        sourceSize.height: 240
                    }
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: popup.availableWidth - 82
                    spacing: 6
                    Text {
                        width: parent.width
                        text: "Install " + picker.gameName
                        color: Theme.textPrimary
                        font.pixelSize: 22; font.weight: Font.Bold
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                    }
                    Text {
                        width: parent.width
                        text: picker.loading ? (picker.store === "Epic" ? "Checking your drives\u2026"
                                                                        : "Checking your Steam libraries\u2026")
                            : picker.libraries.length > 0 ? "Choose a drive." : ""
                        visible: text !== ""
                        color: Theme.textSecondary
                        font.pixelSize: 16
                    }
                }
            }

            Column {
                visible: !picker.loading && picker.libraries.length > 0
                spacing: 8
                Repeater {
                    model: picker.libraries
                    delegate: Rectangle {
                        id: driveRow
                        required property var modelData
                        required property int index
                        readonly property bool chosen: picker.selected === driveRow.index
                        readonly property string name: picker.store === "Epic"
                            ? driveRow.modelData.path
                            : (driveRow.modelData.label ? driveRow.modelData.label : "Local drive")
                              + " (" + driveRow.modelData.drive + ")"

                        width: popup.availableWidth
                        height: 56
                        radius: 10
                        color: driveArea.containsMouse ? Theme.popHover : Theme.bgControl
                        border.width: driveRow.chosen ? 2 : 1
                        border.color: driveRow.chosen ? Theme.blue : Theme.popBorder
                        Behavior on color { ColorAnimation { duration: 100 } }
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: driveRow.name
                        Accessible.checked: driveRow.chosen
                        Accessible.onPressAction: picker.selected = driveRow.index

                        LineIcon {
                            id: star
                            visible: driveRow.modelData.isDefault === true
                            anchors { left: parent.left; leftMargin: 16; verticalCenter: parent.verticalCenter }
                            name: "star"
                            filled: true
                            size: 16
                        }
                        Text {
                            anchors {
                                left: star.visible ? star.right : parent.left
                                leftMargin: star.visible ? 8 : 16
                                right: freeText.left; rightMargin: 12
                                verticalCenter: parent.verticalCenter
                            }
                            elide: Text.ElideRight
                            text: driveRow.name
                            color: Theme.textPrimary
                            font.pixelSize: 16; font.weight: Font.DemiBold
                        }
                        Text {
                            id: freeText
                            anchors { right: tick.left; rightMargin: 10; verticalCenter: parent.verticalCenter }
                            text: picker.formatBytes(driveRow.modelData.freeBytes) + " free"
                            color: Theme.textSecondary
                            font.pixelSize: 15
                        }
                        LineIcon {
                            id: tick
                            anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter }
                            opacity: driveRow.chosen ? 1 : 0
                            name: "check"
                            size: 18
                        }

                        MouseArea {
                            id: driveArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: picker.selected = driveRow.index
                            onDoubleClicked: {
                                picker.selected = driveRow.index
                                picker.install()
                            }
                        }
                    }
                }
            }

            // Said before the click, not after: the fallback is Steam's own
            // window, which is exactly what this picker exists to avoid.
            Text {
                visible: !picker.loading && !picker.clientRoute
                width: popup.availableWidth
                wrapMode: Text.WordWrap
                text: picker.store === "Epic"
                      ? (picker.epicThirdParty !== ""
                         ? "This game installs through " + picker.epicThirdParty + ", so Install will open the Epic Games Launcher."
                         : "Legendary isn't included in this build, so Install will open the Epic Games Launcher.")
                      : "Steam isn't reachable from the launcher right now, so Install will open Steam's own install window."
                color: Theme.caution
                font.pixelSize: 15
            }

            Row {
                spacing: 10
                anchors.right: parent.right

                PillButton {
                    text: "Cancel"
                    onClicked: popup.close()
                }
                PillButton {
                    text: "Install"
                    kind: "primary"
                    enabled: !picker.loading
                    onClicked: picker.install()
                }
            }
        }
    }
}
