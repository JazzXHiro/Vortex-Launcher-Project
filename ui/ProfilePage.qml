pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Effects
import Vortex

// The player's profile: name and pictures, what was played and finished, the
// hours by day, week or month, and the genres. The figures come from
// vortex_bridge_profile.cpp and leave out apps that are not games.
Item {
    id: page

    property var api: vortexApi
    property bool current: false           // it is the page showing
    property bool backgrounded: false
    property bool padInControl: false

    signal openPlayed(bool finishedOnly)
    signal openWishlist()

    property alias flick: flick

    readonly property var profile: page.api ? page.api.profile : ({})
    readonly property var stats: page.api ? page.api.profileStats : ({})
    readonly property bool ready: page.stats.ready === true
    readonly property bool empty: page.ready && page.stats.played === 0

    // The graph and the panels, in proportion to the page.
    readonly property real unit: Math.max(0.75, Math.min(1, page.width / 1500))
    readonly property real sidePad: Math.max(24, Math.min(56, Math.round(page.width * 0.038)))

    onCurrentChanged: {
        if (page.api)
            page.api.setProfileOpen(page.current)
        if (page.current) {
            flick.contentY = 0
            page.padSection = 0
            page.padItem = 0
        } else {
            page.closeMenus()
            nameInput.leave(true)
            chart.listing = false
        }
    }
    Component.onCompleted: if (page.current && page.api) page.api.setProfileOpen(true)

    // ── Graph ───────────────────────────────────────────────────────────────
    property string view: "Hourly"
    property int back: 0
    // Asked again when the figures behind it change.
    readonly property var activity: {
        page.stats
        return page.api && page.ready ? page.api.profileActivity(page.view, page.back) : ({})
    }
    function showView(name) {
        page.view = name
        page.back = 0
    }
    function goBack() { if (page.activity.hasEarlier) page.back += 1 }
    function goForward() { if (page.back > 0) page.back -= 1 }

    function whole(number) { return Number(number || 0).toLocaleString(Qt.locale("en"), "f", 0) }
    function hours(seconds) {
        return seconds > 0 && seconds < 3600 ? "<1" : page.whole(Math.floor(seconds / 3600))
    }

    // ── Genres ──────────────────────────────────────────────────────────────
    readonly property int genreLimit: 8
    property bool allGenres: false
    readonly property var genres: page.stats.genres || []
    readonly property var genresByGames: page.genres.filter((g) => g.known)
        .slice().sort((a, b) => b.games - a.games || b.seconds - a.seconds).slice(0, 5)
    readonly property real mostGenreSeconds: {
        let most = 1
        for (const genre of page.genres)
            most = Math.max(most, genre.seconds)
        return most
    }

    // ── Pictures ────────────────────────────────────────────────────────────
    property string pictureError: ""
    function pick(slot) {
        page.closeMenus()
        page.pictureError = ""
        pictureDialog.slot = slot
        pictureDialog.open()
    }
    function frameRatio(slot) {
        const frame = slot === "banner" ? banner : avatar
        return frame.height > 0 ? frame.width / frame.height : 1
    }
    function readjust(slot) {
        page.closeMenus()
        page.pictureError = ""
        const picture = page.profile[slot]
        if (picture)
            adjustWindow.openFor(slot, picture.url, page.frameRatio(slot), picture)
    }
    readonly property var menuRows: {
        const rows = [{ label: "Change profile picture", act: () => page.pick("avatar") },
                      { label: "Change banner image", act: () => page.pick("banner") }]
        if (page.profile.avatar)
            rows.push({ label: "Adjust profile picture", act: () => page.readjust("avatar") })
        if (page.profile.banner)
            rows.push({ label: "Adjust banner image", act: () => page.readjust("banner") })
        return rows
    }
    readonly property var views: ["Hourly", "Weekly", "Monthly"]

    FileDialog {
        id: pictureDialog
        property string slot: "avatar"
        title: pictureDialog.slot === "banner" ? "Choose a banner image" : "Choose a profile picture"
        nameFilters: ["Pictures (*.png *.jpg *.jpeg *.bmp *.gif)"]
        onAccepted: page.api.stageProfilePicture(pictureDialog.slot, String(pictureDialog.selectedFile))
    }
    AdjustPicture {
        id: adjustWindow
        onSaved: (zoom, cx, cy) => page.api.saveProfilePicture(adjustWindow.slot, zoom, cx, cy)
        onCancelled: page.api.discardProfilePicture(adjustWindow.slot)
    }
    Connections {
        target: page.api
        function onProfilePictureStaged(slot, url) {
            if (page.current)
                adjustWindow.openFor(slot, url, page.frameRatio(slot), null)
            else
                page.api.discardProfilePicture(slot)
        }
        function onProfilePictureFailed(message) { page.pictureError = message }
    }

    function closeMenus() {
        settingsMenu.open = false
    }

    // ── Controller ──────────────────────────────────────────────────────────
    //
    // Up and down go between the sections, left and right along one. An open
    // menu or the adjust window takes everything until it closes.
    readonly property bool modal: adjustWindow.visible
    readonly property bool editingName: nameInput.editing
    // Something handleBack() closes before the page itself.
    readonly property bool layered: page.modal || page.editingName || settingsMenu.open
                                    || chart.listing
    readonly property var sections: {
        const list = [["name", "settings"], ["played", "finished", "wishlisted"]]
        if (page.ready && !page.empty) {
            list.push(["Hourly", "Weekly", "Monthly", "earlier", "later"], ["chart"])
            if (genreToggle.visible)
                list.push(["genres"])
        }
        return list
    }
    property int padSection: 0
    property int padItem: 0
    readonly property string padSpot: {
        const section = page.sections[Math.min(page.padSection, page.sections.length - 1)]
        return section[Math.min(page.padItem, section.length - 1)]
    }
    // Whether the pad's highlight is on this one.
    function onSpot(name) {
        return page.padInControl && page.padSpot === name && !settingsMenu.open
    }

    function openMenu() { return settingsMenu.open ? settingsMenu : null }

    function navigate(direction) {
        if (page.modal) {
            adjustWindow.navigate(direction)
            return
        }
        const menu = page.openMenu()
        if (menu) {
            menu.step(direction)
            return
        }
        if (nameInput.editing)
            return
        if (direction === "up" || direction === "down") {
            const next = Math.max(0, Math.min(page.sections.length - 1,
                                  page.padSection + (direction === "down" ? 1 : -1)))
            // Nothing more to stop at, but still page to read.
            if (next === page.padSection)
                page.adjust(direction)
            else
                page.padItem = 0
            page.padSection = next
            chart.listing = false
            page.reveal()
            return
        }
        if (page.padSpot === "chart") {
            chart.step(direction)
            return
        }
        const count = page.sections[page.padSection].length
        page.padItem = Math.max(0, Math.min(count - 1, page.padItem + (direction === "right" ? 1 : -1)))
    }
    function reveal() {
        const item = { name: header, played: statsRow, Hourly: graphHead, chart: chart,
                       genres: genreToggle }[page.sections[page.padSection][0]]
        if (!item)
            return
        const top = item.mapToItem(flick.contentItem, 0, 0).y
        const limit = Math.max(0, flick.contentHeight + flick.bottomMargin - flick.height)
        let y = flick.contentY
        if (top < y) y = top - 20
        else if (top + item.height > y + flick.height) y = top + item.height - flick.height + 80
        scroll.to = Math.max(0, Math.min(limit, y))
        scroll.restart()
    }
    function accept() {
        if (page.modal) {
            adjustWindow.save()
            return
        }
        const menu = page.openMenu()
        if (menu) {
            menu.choose()
            return
        }
        if (nameInput.editing) {
            nameInput.leave(true)
            return
        }
        switch (page.padSpot) {
        case "name":       nameInput.begin(); break
        case "settings":   settingsMenu.show(); break
        case "played":     page.openPlayed(false); break
        case "finished":   page.openPlayed(true); break
        case "wishlisted": page.openWishlist(); break
        case "earlier":    page.goBack(); break
        case "later":      page.goForward(); break
        case "Hourly":
        case "Weekly":
        case "Monthly":    page.showView(page.padSpot); break
        case "chart":      chart.toggleListing(); break
        case "genres":     page.allGenres = !page.allGenres; break
        }
    }
    // X, in the adjust window only.
    function extra() { if (page.modal) adjustWindow.reset() }
    // One level back; false when there was none.
    function handleBack() {
        if (page.modal) adjustWindow.close()
        else if (page.openMenu()) page.closeMenus()
        else if (nameInput.editing) nameInput.leave(false)
        else if (chart.listing) chart.listing = false
        else return false
        return true
    }
    function adjust(direction) {
        if (page.modal) {
            adjustWindow.padZoom(direction)
            return
        }
        if (direction !== "up" && direction !== "down")
            return
        const limit = Math.max(0, flick.contentHeight + flick.bottomMargin - flick.height)
        const from = scroll.running ? scroll.to : flick.contentY
        scroll.to = Math.max(0, Math.min(limit, from + (direction === "down" ? 140 : -140)))
        scroll.restart()
    }
    // [buttons, label] pairs for the strip along the bottom of the window.
    readonly property var padHints: {
        if (page.modal)
            return [[["LS"], "Move"], [["RS"], "Zoom"], [["X"], "Reset"], [["A"], "Save"], [["B"], "Cancel"]]
        if (settingsMenu.open)
            return [[["A"], "Choose"], [["B"], "Close"]]
        if (nameInput.editing)
            return [[["A"], "Save"], [["B"], "Cancel"]]
        const label = { name: "Edit name", chart: chart.listing ? "Close" : "Show games",
                        Hourly: "Show", Weekly: "Show", Monthly: "Show", earlier: "Earlier", later: "Later", genres: page.allGenres ? "Show fewer" : "Show all" }
        return [[["A"], label[page.padSpot] || "Open"], [["RS"], "Scroll"],
                [["B"], "Close"]]
    }

    NumberAnimation {
        id: scroll
        target: flick
        property: "contentY"
        duration: 200
        easing.type: Easing.OutCubic
    }

    // ── Pieces ──────────────────────────────────────────────────────────────

    component FocusRing: Rectangle {
        property string spot
        anchors { fill: parent; margins: -4 }
        visible: page.onSpot(spot)
        color: "transparent"
        radius: 6
        border.color: Theme.focusRing
        border.width: 2
    }

    // One of the page's sections.
    component Panel: Rectangle {
        color: Theme.bgPanel
        radius: 12
    }
    component PanelTitle: Text {
        color: Theme.textPrimary
        font.pixelSize: 21; font.weight: Font.Bold; font.letterSpacing: -0.4
    }

    // A list of choices under its button. rows: [{ label, on, act }].
    component Choices: Rectangle {
        id: choices
        property var rows: []
        property bool open: false
        property int at: 0
        visible: open
        height: list.height + 12
        radius: 8
        color: Theme.bgPop
        border.color: Theme.popBorder

        function show() {
            page.closeMenus()
            choices.at = Math.max(0, choices.rows.findIndex((row) => row.on === true))
            choices.open = true
        }
        function step(direction) {
            if (direction === "up") choices.at = Math.max(0, choices.at - 1)
            else if (direction === "down") choices.at = Math.min(choices.rows.length - 1, choices.at + 1)
        }
        function choose() {
            const row = choices.rows[choices.at]
            choices.open = false
            if (row) row.act()
        }

        RectangularShadow {
            z: -1
            anchors.fill: parent
            radius: choices.radius
            offset.y: 12
            blur: 36
            color: Theme.dim
        }
        Column {
            id: list
            x: 6; y: 6
            width: choices.width - 12
            Repeater {
                model: choices.rows
                delegate: Rectangle {
                    id: choice
                    required property var modelData
                    required property int index
                    readonly property bool on: choice.modelData.on === true
                    width: list.width
                    height: 44
                    radius: 4
                    color: choiceArea.containsMouse || (page.padInControl && choices.at === choice.index)
                           ? Theme.popHover
                           : "transparent"
                    Text {
                        anchors { left: parent.left; leftMargin: 12; right: parent.right
                                  rightMargin: 12; verticalCenter: parent.verticalCenter }
                        elide: Text.ElideRight
                        text: choice.modelData.label
                        color: choice.on ? Theme.textPrimary : Theme.textBody
                        font.pixelSize: 16
                    }
                    MouseArea {
                        id: choiceArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            choices.at = choice.index
                            choices.choose()
                        }
                    }
                }
            }
        }
    }

    component Figure: Item {
        id: figure
        property string label
        property string value
        property string note
        property string spot
        property bool link: true
        readonly property bool lit: figureArea.containsMouse && !page.padInControl
        signal clicked()
        height: figureColumn.height

        Accessible.role: figure.link ? Accessible.Button : Accessible.StaticText
        Accessible.name: figure.value + " " + figure.label
        Accessible.onPressAction: figure.clicked()

        HoverFill { shown: figure.lit; reachY: 10; radius: 12 }
        Column {
            id: figureColumn
            width: parent.width
            Text {
                text: figure.value
                color: Theme.textPrimary
                font { pixelSize: 46; weight: Font.Black; letterSpacing: -1.6 }
                lineHeight: 0.95
            }
            Text {
                width: parent.width
                text: figure.label
                color: figure.lit ? Theme.textPrimary : Theme.textSecondary
                font.pixelSize: 17
                elide: Text.ElideRight
            }
            Text {
                width: parent.width
                visible: figure.note !== ""
                text: figure.note
                color: Theme.textMuted
                font.pixelSize: 14
                elide: Text.ElideRight
            }
        }
        FocusRing { spot: figure.spot; anchors.margins: -10; radius: 12 }
        MouseArea {
            id: figureArea
            anchors.fill: parent
            enabled: figure.link
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: figure.clicked()
        }
    }

    // ── The page ────────────────────────────────────────────────────────────
    Flickable {
        id: flick
        anchors.fill: parent
        contentWidth: width
        contentHeight: sheet.height
        bottomMargin: 40
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: VortexScrollBar { }
        WheelScroller { view: flick }

        // A press beside an open menu puts it away and does nothing else.
        MouseArea {
            width: flick.width
            height: Math.max(flick.height, sheet.height)
            z: 20
            visible: settingsMenu.open
            onPressed: page.closeMenus()
        }
        // Lies over the sheet rather than in it, above that.
        Choices {
            id: settingsMenu
            x: picturesButton.x + picturesButton.width - width
            y: picturesButton.y + picturesButton.height + 8
            z: 30
            width: 250
            rows: page.menuRows
        }

        Column {
            id: sheet
            width: flick.width

            // ── Picture, name and banner ────────────────────────────────────
            Item {
                id: header
                width: sheet.width
                height: 306

                Rectangle {
                    id: banner
                    width: parent.width
                    height: 240
                    color: Theme.bgRaised

                    // Until a banner is chosen, the most played game's artwork.
                    Image {
                        anchors.fill: parent
                        visible: !bannerPicture.shown && status === Image.Ready
                        source: page.current && !page.backgrounded && !page.profile.banner
                                ? (page.stats.topArt || "") : ""
                        sourceSize.width: 1920
                        fillMode: Image.PreserveAspectCrop
                        clip: true
                        asynchronous: true
                    }
                    FittedPicture {
                        id: bannerPicture
                        anchors.fill: parent
                        picture: page.profile.banner || null
                        wanted: page.current && !page.backgrounded
                    }
                    // Down to the page, which the name stands on.
                    Rectangle {
                        anchors.fill: parent
                        gradient: Gradient {
                            GradientStop { position: 0.0; color: Qt.alpha(Theme.bgWindow, 0.1) }
                            GradientStop { position: 0.3; color: Qt.alpha(Theme.bgWindow, 0.1) }
                            GradientStop { position: 1.0; color: Theme.bgWindow }
                        }
                    }
                }

                // A ring of the page round the picture, off the banner.
                Rectangle {
                    x: page.sidePad; y: 168
                    width: 136; height: 136; radius: 68
                    color: Theme.bgWindow
                    Rectangle {
                        id: avatar
                        anchors.centerIn: parent
                        width: 128; height: 128
                        color: Theme.bgActive
                        layer.enabled: true
                        layer.smooth: true
                        layer.effect: RoundedCorners { radius: 64 }
                        ProfileSilhouette {
                            anchors.fill: parent
                            visible: !avatarPicture.shown
                        }
                        FittedPicture {
                            id: avatarPicture
                            anchors.fill: parent
                            picture: page.profile.avatar || null
                            wanted: page.current && !page.backgrounded
                        }
                    }
                }

                // ── Name ────────────────────────────────────────────────────
                Item {
                    id: nameBox
                    x: page.sidePad + 136 + 24
                    y: 204
                    width: nameInput.editing ? Math.min(460, nameLimit)
                                             : Math.min(nameText.implicitWidth + 54, nameLimit)
                    height: 64
                    readonly property real nameLimit: picturesButton.x - x - 24

                    Text {
                        id: nameText
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(implicitWidth, nameBox.nameLimit - 54)
                        visible: !nameInput.editing
                        elide: Text.ElideRight
                        text: page.profile.name || ""
                        color: Theme.textPrimary
                        font { pixelSize: 40; weight: Font.Black; letterSpacing: -1.4 }
                    }
                    RoundButton {
                        id: renameButton
                        anchors { left: nameText.right; leftMargin: 14; verticalCenter: parent.verticalCenter }
                        visible: !nameInput.editing
                        icon: "pen"; label: "Edit name"; quiet: true; iconSize: 18
                        mouseInControl: !page.padInControl
                        onClicked: nameInput.begin()
                    }
                    MouseArea {
                        anchors { left: parent.left; top: parent.top; bottom: parent.bottom }
                        width: nameText.width
                        visible: !nameInput.editing
                        cursorShape: Qt.IBeamCursor
                        onClicked: nameInput.begin()
                    }
                    FocusRing {
                        spot: "name"
                        visible: page.onSpot("name") && !nameInput.editing
                        anchors.leftMargin: -12
                        radius: 12
                    }

                    Rectangle {
                        anchors { fill: parent; leftMargin: -12 }
                        visible: nameInput.editing
                        color: Theme.bgInput
                        radius: 8
                        border.width: 2
                        border.color: Theme.focusRing
                    }
                    TextInput {
                        id: nameInput
                        property bool editing: false
                        // The caret and the letters stay where the name stood.
                        anchors { fill: parent; rightMargin: 12 }
                        visible: nameInput.editing
                        verticalAlignment: TextInput.AlignVCenter
                        clip: true
                        maximumLength: 32
                        color: Theme.textPrimary
                        selectionColor: Theme.blue
                        selectedTextColor: Theme.inkOnBlue
                        selectByMouse: true
                        font: nameText.font

                        function begin() {
                            page.closeMenus()
                            nameInput.text = nameText.text
                            nameInput.editing = true
                            nameInput.forceActiveFocus()
                            nameInput.selectAll()
                        }
                        function leave(keep) {
                            if (!nameInput.editing)
                                return
                            nameInput.editing = false
                            if (keep)
                                page.api.setProfileName(nameInput.text)
                            nameInput.focus = false
                        }
                        onAccepted: nameInput.leave(true)
                        onActiveFocusChanged: if (!activeFocus) nameInput.leave(true)
                        Keys.onEscapePressed: nameInput.leave(false)
                    }
                }

                Text {
                    anchors { left: parent.left; leftMargin: page.sidePad; top: parent.top; topMargin: 24 }
                    visible: page.pictureError !== ""
                    text: page.pictureError
                    color: Theme.dangerText
                    font.pixelSize: 16
                    // Readable over any banner.
                    Rectangle {
                        z: -1
                        anchors { fill: parent; margins: -10 }
                        radius: 8
                        color: Theme.overlayStrong
                    }
                }

                PillButton {
                    id: picturesButton
                    x: parent.width - page.sidePad - width
                    y: 214
                    text: "Edit pictures"
                    focused: page.onSpot("settings")
                    mouseInControl: !page.padInControl
                    onClicked: settingsMenu.open ? page.closeMenus() : settingsMenu.show()
                }
            }

            Item { width: 1; height: 34 }

            // ── Totals ──────────────────────────────────────────────────────
            Row {
                id: statsRow
                x: page.sidePad
                readonly property real slot: (sheet.width - 2 * page.sidePad) / 4
                Figure {
                    width: statsRow.slot - 16
                    label: "Played"
                    value: page.ready ? page.whole(page.stats.played) : "–"
                    note: page.stats.overAnHour > 0 ? page.whole(page.stats.overAnHour) + " over 1 hour" : ""
                    spot: "played"
                    onClicked: page.openPlayed(false)
                }
                spacing: 16
                Figure {
                    width: statsRow.slot - 16
                    label: "Hours played"
                    value: page.ready ? page.hours(page.stats.seconds) : "–"
                    link: false
                }
                Figure {
                    width: statsRow.slot - 16
                    label: "Finished games"
                    value: page.ready ? page.whole(page.stats.finished) : "–"
                    spot: "finished"
                    onClicked: page.openPlayed(true)
                }
                Figure {
                    width: statsRow.slot - 16
                    label: "Wishlisted games"
                    value: page.whole(page.api ? page.api.wishlistGames.length : 0)
                    spot: "wishlisted"
                    onClicked: page.openWishlist()
                }
            }

            Column {
                visible: page.empty
                width: sheet.width
                topPadding: 100
                spacing: 8
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: "Nothing played yet"
                    color: Theme.textPrimary
                    font.pixelSize: 24; font.weight: Font.Bold
                }
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: "Launch a game and your hours and genres show up here."
                    color: Theme.textSecondary
                    font.pixelSize: 16
                }
            }

            Item { width: 1; height: 40 }

            // ── Playing time ────────────────────────────────────────────────
            Panel {
                id: graphPanel
                visible: page.ready && !page.empty
                x: page.sidePad
                width: sheet.width - 2 * x
                height: chart.y + chart.height + 24

                Item {
                    id: graphHead
                    x: 24
                    y: 24
                    width: parent.width - 2 * x
                    height: 72

                    PanelTitle { text: "Playing time" }
                    Row {
                        y: 32
                        spacing: 0
                        Text {
                            text: chart.duration(page.activity.seconds || 0)
                            color: Theme.textPrimary
                            font { pixelSize: 17; weight: Font.Bold }
                        }
                        Text {
                            text: page.activity.label ? ", " + page.activity.label : ""
                            color: Theme.textBody
                            font.pixelSize: 17
                        }
                    }

                    Row {
                        anchors.right: parent.right
                        spacing: 8
                        SegmentedPicker {
                            anchors.verticalCenter: parent.verticalCenter
                            options: page.views.map((name) => ({ value: name, label: name }))
                            value: page.view
                            mouseInControl: !page.padInControl
                            focusedIndex: page.padInControl ? page.views.indexOf(page.padSpot) : -1
                            onPicked: (name) => page.showView(name)
                        }
                        RoundButton {
                            size: 44; icon: "left"; label: "Earlier"; quiet: true
                            enabled: page.activity.hasEarlier === true
                            mouseInControl: !page.padInControl
                            onClicked: page.goBack()
                            FocusRing { spot: "earlier"; anchors.margins: 0; radius: Theme.hoverRadius }
                        }
                        RoundButton {
                            size: 44; icon: "right"; label: "Later"; quiet: true
                            enabled: page.back > 0
                            mouseInControl: !page.padInControl
                            onClicked: page.goForward()
                            FocusRing { spot: "later"; anchors.margins: 0; radius: Theme.hoverRadius }
                        }
                    }
                }
                ActivityChart {
                    id: chart
                    x: graphHead.x
                    y: graphHead.y + graphHead.height
                    width: graphHead.width
                    height: Math.max(280, Math.min(460, page.height - 420))
                    unit: page.unit
                    activity: page.activity
                    atPresent: page.back === 0
                    mouseInControl: !page.padInControl
                    padFocused: page.onSpot("chart")
                }
                FocusRing {
                    spot: "chart"
                    radius: 14
                    // Clear of the total above it.
                    anchors { fill: chart; margins: -10 * page.unit; topMargin: 4 * page.unit }
                }
            }

            Item { width: 1; height: 24 }

            // ── Genres ──────────────────────────────────────────────────────
            Row {
                id: genreRow
                visible: graphPanel.visible
                x: graphPanel.x
                spacing: 24
                readonly property bool ranked: page.genresByGames.length > 0
                readonly property real tall: Math.max(hoursColumn.height, rankColumn.height) + 48

                Panel {
                    width: genreRow.ranked ? (graphPanel.width - genreRow.spacing) * 0.615 : graphPanel.width
                    height: genreRow.tall
                    Column {
                        id: hoursColumn
                        x: 24
                        y: 24
                        width: parent.width - 2 * x
                        PanelTitle { text: "Hours by genre" }
                        Item { width: 1; height: 20 * page.unit }
                        Repeater {
                            model: page.allGenres ? page.genres : page.genres.slice(0, page.genreLimit)
                            delegate: Item {
                                id: hoursRow
                                required property var modelData
                                width: hoursColumn.width
                                height: 52 * page.unit
                                Text {
                                    id: genreName
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 260 * page.unit
                                    elide: Text.ElideRight
                                    text: hoursRow.modelData.name
                                    color: hoursRow.modelData.known ? Theme.textPrimary : Theme.textSecondary
                                    font.pixelSize: Math.max(13, 20 * page.unit)
                                }
                                Rectangle {
                                    id: track
                                    anchors { left: genreName.right; leftMargin: 24 * page.unit
                                              right: genreHours.left; rightMargin: 24 * page.unit
                                              verticalCenter: parent.verticalCenter }
                                    height: 10 * page.unit
                                    radius: height / 2
                                    color: Theme.bgEmphasis
                                    Rectangle {
                                        width: Math.max(height, track.width * hoursRow.modelData.seconds
                                                                / page.mostGenreSeconds)
                                        height: parent.height
                                        radius: track.radius
                                        color: hoursRow.modelData.known ? Theme.blue : Theme.bgSwitchHandle
                                    }
                                }
                                Text {
                                    id: genreHours
                                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                    width: 90 * page.unit
                                    horizontalAlignment: Text.AlignRight
                                    text: page.hours(hoursRow.modelData.seconds) + " h"
                                    color: Theme.textPrimary
                                    font { pixelSize: Math.max(13, 20 * page.unit); weight: Font.DemiBold }
                                }
                            }
                        }
                        Item {
                            visible: genreToggle.visible
                            width: 1; height: 24 * page.unit
                        }
                        Text {
                            id: genreToggle
                            visible: graphPanel.visible && page.genres.length > page.genreLimit
                            text: page.allGenres ? "Show fewer" : "Show all " + page.genres.length + " genres"
                            color: genreToggleArea.containsMouse ? Theme.linkHover : Theme.blue
                            font.pixelSize: Math.max(14, 18 * page.unit)
                            FocusRing { spot: "genres"; anchors.margins: -8; radius: 8 }
                            MouseArea {
                                id: genreToggleArea
                                anchors { fill: parent; margins: -8 }
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: page.allGenres = !page.allGenres
                            }
                        }
                    }
                }

                Panel {
                    id: rankPanel
                    visible: genreRow.ranked
                    width: (graphPanel.width - genreRow.spacing) * 0.385
                    height: genreRow.tall
                    readonly property var first: page.genresByGames[0] || ({ name: "", games: 0 })
                    function games(count) { return page.whole(count) + (count === 1 ? " game" : " games") }

                    Column {
                        id: rankColumn
                        x: 24
                        y: 24
                        width: parent.width - 2 * x
                        PanelTitle { text: "Most played genres" }
                        Item { width: 1; height: 20 * page.unit }
                        // Smaller when the genre's name is a long one.
                        Text {
                            width: parent.width
                            height: 88 * page.unit
                            verticalAlignment: Text.AlignVCenter
                            text: rankPanel.first.name
                            color: Theme.textPrimary
                            fontSizeMode: Text.HorizontalFit
                            minimumPixelSize: 14
                            elide: Text.ElideRight
                            font { pixelSize: 72 * page.unit; bold: true; letterSpacing: -1 }
                        }
                        Text {
                            height: 56 * page.unit
                            text: rankPanel.games(rankPanel.first.games)
                            color: Theme.blue
                            font.pixelSize: Math.max(14, 22 * page.unit)
                        }
                        Repeater {
                            model: page.genresByGames.slice(1)
                            delegate: Item {
                                id: rankRow
                                required property var modelData
                                required property int index
                                width: rankColumn.width
                                height: 84 * page.unit
                                Rectangle {
                                    width: parent.width; height: 1
                                    color: Theme.bgEmphasis
                                }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: rankRow.index + 2
                                    color: Theme.textMuted
                                    font.pixelSize: Math.max(13, 20 * page.unit)
                                }
                                Text {
                                    anchors { left: parent.left; leftMargin: 44 * page.unit
                                              right: rankCount.left; rightMargin: 16 * page.unit
                                              verticalCenter: parent.verticalCenter }
                                    elide: Text.ElideRight
                                    text: rankRow.modelData.name
                                    color: Theme.textPrimary
                                    font { pixelSize: Math.max(15, 28 * page.unit); weight: Font.DemiBold }
                                }
                                Text {
                                    id: rankCount
                                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                    text: rankPanel.games(rankRow.modelData.games)
                                    color: Theme.textSecondary
                                    font.pixelSize: Math.max(13, 20 * page.unit)
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
