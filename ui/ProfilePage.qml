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
    // Its entrance is over. The close button comes up under the button that
    // opens the page, so a double click there would shut it again.
    property bool landed: true
    property bool backgrounded: false
    property bool padInControl: false

    signal openPlayed(bool finishedOnly)
    signal openWishlist()
    signal closeRequested()

    property alias flick: flick

    readonly property var profile: page.api ? page.api.profile : ({})
    readonly property var stats: page.api ? page.api.profileStats : ({})
    readonly property bool ready: page.stats.ready === true
    readonly property bool empty: page.ready && page.stats.played === 0

    // Drawn for a 1920 px window, and in proportion in any other.
    readonly property real unit: Math.max(0.6, Math.min(1.5, page.width / 1920))

    // How much of the page's grey lies over the banner's colour where it runs
    // on behind the totals: enough for the labels to read on a white banner.
    readonly property real totalsShade: 0.82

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
        viewMenu.open = false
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
    readonly property var viewRows: ["Hourly", "Weekly", "Monthly"].map(
        (name) => ({ label: name, on: name === page.view, act: () => page.showView(name) }))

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
        viewMenu.open = false
    }

    // ── Controller ──────────────────────────────────────────────────────────
    //
    // Up and down go between the sections, left and right along one. An open
    // menu or the adjust window takes everything until it closes.
    readonly property bool modal: adjustWindow.visible
    readonly property bool editingName: nameInput.editing
    // Something handleBack() closes before the page itself.
    readonly property bool layered: page.modal || page.editingName || settingsMenu.open
                                    || viewMenu.open || chart.listing
    readonly property var sections: {
        const list = [["name", "settings"], ["played", "finished", "wishlisted"]]
        if (page.ready && !page.empty) {
            list.push(["earlier", "later", "by"], ["chart"])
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
        return page.padInControl && page.padSpot === name && !settingsMenu.open && !viewMenu.open
    }

    function openMenu() { return settingsMenu.open ? settingsMenu : viewMenu.open ? viewMenu : null }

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
        const item = { name: header, played: statsRow, earlier: graphHead, chart: chart,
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
        case "by":         viewMenu.show(); break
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
            return [[["LS"], "MOVE"], [["RS"], "ZOOM"], [["X"], "RESET"], [["A"], "SAVE"], [["B"], "CANCEL"]]
        if (settingsMenu.open || viewMenu.open)
            return [[["A"], "CHOOSE"], [["B"], "CLOSE"]]
        if (nameInput.editing)
            return [[["A"], "SAVE"], [["B"], "CANCEL"]]
        const label = { name: "EDIT NAME", chart: chart.listing ? "CLOSE" : "SHOW GAMES",
                        earlier: "EARLIER", later: "LATER", genres: page.allGenres ? "SHOW FEWER" : "SHOW ALL" }
        return [[["A"], label[page.padSpot] || "OPEN"], [["RS"], "SCROLL"],
                [["B"], "CLOSE"]]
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

    // The arrow beside a figure that leads somewhere, and in the period's buttons.
    component Glyph: Text {
        font.family: page.iconFont
        font.pixelSize: 16 * page.unit
        color: Theme.textPrimary
    }

    // One of the page's sections, a step lighter than the page.
    component Panel: Rectangle {
        color: Theme.bgRaised
        radius: 20 * page.unit
    }
    component PanelTitle: Text {
        color: Theme.textSecondary
        font.pixelSize: Math.max(14, 20 * page.unit)
        height: 28 * page.unit
        verticalAlignment: Text.AlignVCenter
    }

    // A list of choices under its button. rows: [{ label, on, act }].
    component Choices: Rectangle {
        id: choices
        property var rows: []
        property bool open: false
        property int at: 0
        visible: open
        height: list.height + 12
        radius: 14
        color: Theme.bgActive
        border.color: Theme.borderControl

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
                    height: Math.max(34, 46 * page.unit)
                    radius: 8
                    color: choiceArea.containsMouse || (page.padInControl && choices.at === choice.index)
                           ? Theme.bgInert
                           : choice.on && !page.padInControl ? Theme.bgEmphasis : "transparent"
                    Text {
                        anchors { left: parent.left; leftMargin: 12; right: parent.right
                                  rightMargin: 12; verticalCenter: parent.verticalCenter }
                        elide: Text.ElideRight
                        text: choice.modelData.label
                        color: choice.on ? Theme.textPrimary : Theme.textBody
                        font.pixelSize: Math.max(14, 18 * page.unit)
                    }
                    // With the pad, the fill is where it is; this is what is set.
                    Glyph {
                        visible: choice.on && page.padInControl
                        anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                        text: String.fromCharCode(0xE73E)   // checkmark
                        color: Theme.steamAccent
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
        signal clicked()
        height: 168 * page.unit

        Rectangle {
            anchors.fill: parent
            visible: figureArea.containsMouse
            color: Theme.glassChipBottom
        }
        Column {
            id: figureColumn
            x: 48 * page.unit
            y: 26 * page.unit
            spacing: 2 * page.unit
            Row {
                spacing: 8 * page.unit
                Text {
                    text: figure.label
                    color: figureArea.containsMouse ? Theme.textPrimary : Theme.textSecondary
                    font.pixelSize: Math.max(13, 20 * page.unit)
                }
                Glyph {
                    visible: figure.link
                    anchors.verticalCenter: parent.verticalCenter
                    text: String.fromCharCode(0xE76C)
                    font.pixelSize: Math.max(9, 12 * page.unit)
                    color: figureArea.containsMouse ? Theme.textPrimary : Theme.textSecondary
                }
            }
            Row {
                spacing: 16 * page.unit
                Text {
                    id: figureValue
                    text: figure.value
                    color: Theme.textPrimary
                    font { pixelSize: 68 * page.unit; weight: Font.DemiBold; letterSpacing: -1 }
                    lineHeight: 0.9
                }
                Text {
                    anchors.baseline: figureValue.baseline
                    visible: figure.note !== ""
                    text: figure.note
                    color: Theme.textSecondary
                    font.pixelSize: Math.max(12, 18 * page.unit)
                }
            }
        }
        Item {
            anchors { fill: parent; leftMargin: 24 * page.unit; rightMargin: 24 * page.unit
                      topMargin: 14 * page.unit; bottomMargin: 14 * page.unit }
            FocusRing { spot: figure.spot; radius: 14 }
        }
        MouseArea {
            id: figureArea
            anchors.fill: parent
            enabled: figure.link
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: figure.clicked()
        }
    }

    component ArrowButton: Rectangle {
        id: arrow
        property string glyph
        property string spot
        property bool usable: true
        signal clicked()
        width: 48 * page.unit; height: width; radius: 12 * page.unit
        color: arrowArea.containsMouse && arrow.usable ? Theme.bgInert : "transparent"
        Glyph {
            anchors.centerIn: parent
            text: arrow.glyph
            color: arrow.usable ? Theme.textPrimary : Theme.textFaint
        }
        FocusRing { spot: arrow.spot; anchors.margins: 0; radius: arrow.radius }
        MouseArea {
            id: arrowArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: arrow.usable ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: arrow.clicked()
        }
    }

    readonly property string iconFont: Qt.fontFamilies().indexOf("Segoe Fluent Icons") >= 0
                                       ? "Segoe Fluent Icons" : "Segoe MDL2 Assets"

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
            visible: settingsMenu.open || viewMenu.open
            onPressed: page.closeMenus()
        }
        // Both menus lie over the sheet rather than in it, above that.
        Choices {
            id: settingsMenu
            x: flick.width - width - closeButton.anchors.margins
            y: settingsButton.y + settingsButton.height + 8
            z: 30
            width: Math.max(230, 280 * page.unit)
            rows: page.menuRows
        }
        Choices {
            id: viewMenu
            x: graphPanel.x + graphHead.x + graphHead.width - width
            y: graphPanel.y + graphHead.y + viewButton.height + 8
            z: 30
            width: viewButton.width
            rows: page.viewRows
        }

        Column {
            id: sheet
            width: flick.width

            // ── Picture, name and banner ────────────────────────────────────
            Item {
                id: header
                width: sheet.width
                height: 340 * page.unit

                Rectangle {
                    id: avatar
                    width: 420 * page.unit
                    height: parent.height
                    color: Theme.bgActive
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

                Item {
                    id: banner
                    anchors { left: avatar.right; right: parent.right }
                    height: parent.height

                    // What the light behind the totals is taken from.
                    Rectangle {
                        id: bannerArt
                        anchors.fill: parent
                        color: Theme.steamBg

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
                        // Keeps the name readable on any picture.
                        Rectangle {
                            width: parent.width * 0.62
                            height: parent.height
                            gradient: Gradient {
                                orientation: Gradient.Horizontal
                                GradientStop { position: 0.0; color: Qt.alpha(Theme.artScrim, 0.7) }
                                GradientStop { position: 0.55; color: Qt.alpha(Theme.artScrim, 0.35) }
                                GradientStop { position: 1.0; color: Qt.alpha(Theme.artScrim, 0) }
                            }
                        }
                    }
                    // Down to the shade the totals start from.
                    Rectangle {
                        anchors.bottom: parent.bottom
                        width: parent.width
                        height: 130 * page.unit
                        gradient: Gradient {
                            GradientStop { position: 0.0; color: Qt.alpha(Theme.bgPanel, 0) }
                            GradientStop { position: 1.0; color: Qt.alpha(Theme.bgPanel, page.totalsShade) }
                        }
                    }

                    // ── Name ────────────────────────────────────────────────
                    Item {
                        id: nameBox
                        x: 48 * page.unit
                        anchors { bottom: parent.bottom; bottomMargin: 24 * page.unit }
                        width: Math.min(nameInput.editing ? nameLimit : nameText.implicitWidth + 60 * page.unit,
                                        nameLimit)
                        height: 108 * page.unit
                        readonly property real nameLimit: banner.width - 96 * page.unit

                        Text {
                            id: nameText
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.min(implicitWidth, nameBox.nameLimit - 60 * page.unit)
                            visible: !nameInput.editing
                            elide: Text.ElideRight
                            text: page.profile.name || ""
                            color: Theme.textPrimary
                            font { pixelSize: 88 * page.unit; bold: true; letterSpacing: -1 }
                        }
                        Glyph {
                            anchors { left: nameText.right; leftMargin: 20 * page.unit
                                      verticalCenter: parent.verticalCenter }
                            visible: !nameInput.editing && (nameArea.containsMouse || page.onSpot("name"))
                            text: String.fromCharCode(0xE70F)   // pencil
                            font.pixelSize: 26 * page.unit
                            color: Theme.textBody
                        }
                        MouseArea {
                            id: nameArea
                            anchors.fill: parent
                            visible: !nameInput.editing
                            hoverEnabled: true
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
                            color: Theme.overlayButton
                            radius: 12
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
                            selectionColor: Theme.steamAccent
                            selectedTextColor: Theme.textInverse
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
                        anchors { left: parent.left; leftMargin: 48 * page.unit
                                  top: parent.top; topMargin: 32 }
                        visible: page.pictureError !== ""
                        text: page.pictureError
                        color: Theme.dangerText
                        font.pixelSize: 18
                        // Readable over any banner.
                        Rectangle {
                            z: -1
                            anchors { fill: parent; margins: -8 }
                            radius: 8
                            color: Theme.scrim
                        }
                    }

                    // ── Settings ────────────────────────────────────────────
                    Rectangle {
                        id: settingsButton
                        // Beside the close button, and its twin.
                        anchors { right: parent.right; rightMargin: 20 + closeButton.width + 10
                                  top: parent.top; topMargin: 20 }
                        width: closeButton.width; height: width; radius: closeButton.radius
                        color: settingsArea.containsMouse || settingsMenu.open ? Theme.bgEmphasis
                                                                              : Theme.overlayButton
                        border.color: Theme.filterBoxEdge
                        Glyph {
                            anchors.centerIn: parent
                            text: String.fromCharCode(0xE713)   // gear
                            font.pixelSize: 22
                        }
                        FocusRing { spot: "settings"; radius: 14 }
                        MouseArea {
                            id: settingsArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: settingsMenu.open ? page.closeMenus() : settingsMenu.show()
                        }
                    }
                }
            }

            // ── Totals ──────────────────────────────────────────────────────
            Item {
                id: statsRow
                width: sheet.width
                height: 168 * page.unit

                // The foot of the banner turned over and blurred, so its colour
                // runs on down behind the figures; on the left, turned over
                // sideways as well, to carry on under the profile picture.
                Item {
                    anchors.fill: parent
                    layer.enabled: true
                    layer.smooth: true
                    layer.textureSize: Qt.size(Math.max(1, Math.ceil(width / 8)),
                                               Math.max(1, Math.ceil(height / 8)))
                    layer.effect: MultiEffect {
                        blurEnabled: true
                        blur: 1.0
                        blurMax: 48
                        autoPaddingEnabled: false
                    }
                    ShaderEffectSource {
                        id: bannerFoot
                        x: avatar.width
                        width: banner.width; height: parent.height
                        sourceItem: bannerArt
                        sourceRect: Qt.rect(0, banner.height - height, width, height)
                        textureSize: Qt.size(Math.max(1, Math.ceil(width / 4)),
                                             Math.max(1, Math.ceil(height / 4)))
                        transform: Scale { origin.y: bannerFoot.height / 2; yScale: -1 }
                    }
                    ShaderEffectSource {
                        id: bannerFootLeft
                        width: avatar.width; height: parent.height
                        sourceItem: bannerArt
                        sourceRect: Qt.rect(0, banner.height - height, width, height)
                        textureSize: Qt.size(Math.max(1, Math.ceil(width / 4)),
                                             Math.max(1, Math.ceil(height / 4)))
                        transform: Scale { origin.x: bannerFootLeft.width / 2; origin.y: bannerFootLeft.height / 2
                                           xScale: -1; yScale: -1 }
                    }
                }
                Rectangle {
                    anchors.fill: parent
                    gradient: Gradient {
                        GradientStop { position: 0.0; color: Qt.alpha(Theme.bgPanel, page.totalsShade) }
                        GradientStop { position: 1.0; color: Theme.bgPanel }
                    }
                }

                Row {
                    Figure {
                        width: avatar.width
                        label: "Played"
                        value: page.ready ? page.whole(page.stats.played) : "–"
                        note: page.stats.overAnHour > 0 ? page.whole(page.stats.overAnHour) + " over 1 hour" : ""
                        spot: "played"
                        onClicked: page.openPlayed(false)
                    }
                    Figure {
                        width: banner.width / 3
                        label: "Hours played"
                        value: page.ready ? page.hours(page.stats.seconds) : "–"
                        link: false
                    }
                    Figure {
                        width: banner.width / 3
                        label: "Finished games"
                        value: page.ready ? page.whole(page.stats.finished) : "–"
                        spot: "finished"
                        onClicked: page.openPlayed(true)
                    }
                    Figure {
                        width: banner.width / 3
                        label: "Wishlisted games"
                        value: page.whole(page.api ? page.api.wishlistGames.length : 0)
                        spot: "wishlisted"
                        onClicked: page.openWishlist()
                    }
                }
            }

            Text {
                visible: page.empty
                width: sheet.width
                topPadding: 100
                horizontalAlignment: Text.AlignHCenter
                text: "NOTHING PLAYED YET\nLaunch a game and your hours and genres show up here"
                color: Theme.textSecondary
                font { pixelSize: 16; bold: true; letterSpacing: 2 }
            }

            Item { width: 1; height: 16 * page.unit }

            // ── Playing time ────────────────────────────────────────────────
            Panel {
                id: graphPanel
                visible: page.ready && !page.empty
                x: 24 * page.unit
                width: sheet.width - 2 * x
                height: chart.y + chart.height + 24 * page.unit

                Item {
                    id: graphHead
                    x: 24 * page.unit
                    y: 28 * page.unit
                    width: parent.width - 2 * x
                    height: 96 * page.unit

                    PanelTitle { text: "Playing time" }
                    Text {
                        y: 28 * page.unit
                        text: chart.duration(page.activity.seconds || 0)
                        color: Theme.textPrimary
                        font { pixelSize: 48 * page.unit; weight: Font.DemiBold; letterSpacing: -0.5 }
                    }

                    Row {
                        anchors.right: parent.right
                        spacing: 24 * page.unit

                        Rectangle {
                            width: period.width
                            height: 48 * page.unit
                            radius: 12 * page.unit
                            color: Theme.bgControl
                            Row {
                                id: period
                                ArrowButton {
                                    glyph: String.fromCharCode(0xE76B)
                                    spot: "earlier"
                                    usable: page.activity.hasEarlier === true
                                    onClicked: page.goBack()
                                }
                                Text {
                                    width: Math.max(implicitWidth, 220 * page.unit)
                                    anchors.verticalCenter: parent.verticalCenter
                                    horizontalAlignment: Text.AlignHCenter
                                    text: page.activity.label || ""
                                    color: Theme.textBody
                                    font.pixelSize: Math.max(13, 18 * page.unit)
                                }
                                ArrowButton {
                                    glyph: String.fromCharCode(0xE76C)
                                    spot: "later"
                                    usable: page.back > 0
                                    onClicked: page.goForward()
                                }
                            }
                        }
                        Row {
                            spacing: 12 * page.unit
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: "By"
                                color: Theme.textSecondary
                                font.pixelSize: Math.max(13, 18 * page.unit)
                            }
                            Rectangle {
                                id: viewButton
                                width: Math.max(130, 170 * page.unit)
                                height: 48 * page.unit
                                radius: 12 * page.unit
                                color: viewArea.containsMouse || viewMenu.open ? Theme.bgInert : Theme.bgControl
                                Text {
                                    anchors { left: parent.left; leftMargin: 16; verticalCenter: parent.verticalCenter }
                                    text: page.view
                                    color: Theme.textPrimary
                                    font.pixelSize: Math.max(13, 18 * page.unit)
                                }
                                Glyph {
                                    anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
                                    text: String.fromCharCode(0xE70D)   // chevron down
                                    font.pixelSize: 12
                                    color: Theme.textSecondary
                                }
                                FocusRing { spot: "by"; anchors.margins: 0; radius: viewButton.radius }
                                MouseArea {
                                    id: viewArea
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: viewMenu.open ? page.closeMenus() : viewMenu.show()
                                }
                            }
                        }
                    }
                }
                ActivityChart {
                    id: chart
                    x: graphHead.x
                    y: graphHead.y + graphHead.height
                    width: graphHead.width
                    // So that the panel ends where the window does.
                    height: Math.max(300 * page.unit,
                                     Math.min(560 * page.unit, page.height - 696 * page.unit))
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

            Item { width: 1; height: 24 * page.unit }

            // ── Genres ──────────────────────────────────────────────────────
            Row {
                id: genreRow
                visible: graphPanel.visible
                x: graphPanel.x
                spacing: 24 * page.unit
                readonly property bool ranked: page.genresByGames.length > 0
                readonly property real tall: Math.max(584 * page.unit, hoursColumn.height + 56 * page.unit)

                Panel {
                    width: genreRow.ranked ? (graphPanel.width - genreRow.spacing) * 0.615 : graphPanel.width
                    height: genreRow.tall
                    Column {
                        id: hoursColumn
                        x: 24 * page.unit
                        y: 28 * page.unit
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
                                        color: hoursRow.modelData.known ? Theme.steamAccent : Theme.bgSwitchHandle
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
                            color: genreToggleArea.containsMouse ? Theme.linkHover : Theme.steamAccent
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
                        x: 24 * page.unit
                        y: 28 * page.unit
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
                            color: Theme.steamAccent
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

    // ── Close ───────────────────────────────────────────────────────────────
    // Outside the Flickable, so it stays put while the page scrolls. For the
    // mouse; the pad has Back.
    Rectangle {
        id: closeButton
        readonly property bool hovered: closeArea.containsMouse && !page.padInControl
        anchors { top: parent.top; right: parent.right; margins: 20 }
        width: 44; height: 44; radius: 10
        color: closeButton.hovered ? Theme.bgEmphasis : Theme.overlayButton
        border.width: closeButton.hovered ? 2 : 1
        border.color: closeButton.hovered ? Theme.focusRing : Theme.filterBoxEdge
        scale: closeButton.hovered ? 1.1 : 1.0
        Behavior on color { ColorAnimation { duration: 150 } }
        Behavior on scale { NumberAnimation { duration: 150; easing.type: Easing.OutQuart } }

        Image {
            anchors.centerIn: parent
            width: 20; height: 20
            source: "assets/close.png"
            sourceSize { width: 40; height: 40 }
            fillMode: Image.PreserveAspectFit
            smooth: true
        }
        MouseArea {
            id: closeArea
            anchors.fill: parent
            enabled: page.landed
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: page.closeRequested()
        }
    }
}
