pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Shapes
import Vortex

// The Library's sort and filter panel. Slides in over the right side of the
// grid, faded by the same movement, and back out the way it came.
//
// Only the fills are translucent: the panel's black and the boxes' grey each
// carry their own alpha, so everything drawn on them stays solid. The covers
// they let through are blurred.
//
//   [ sort by, status            ] [ game mode      ]
//   [ genre ] [ platform ] [ library ] [ release year ]
//
// Everything it shows and changes is LibraryFilter.qml's.
Item {
    id: panel

    required property var filter
    property bool open: false
    // No slide, only a short fade.
    property bool reducedMotion: false
    // From the panel's place to just past the window's right edge.
    property real slideDistance: panel.width
    // What lies under the panel, for the blur, and where the panel sits in it.
    // Never anything that holds the panel itself.
    property Item backdropItem: null
    property point backdropAt: Qt.point(0, 0)
    // Where the window's visible part ends, for the drop-down.
    property real windowEnd: panel.Window.height

    readonly property bool editing: fromField.editing || toField.editing

    // ── Coming and going ─────────────────────────────────────────────────────

    // 0 off the window's right edge, 1 in place.
    property real reveal: 0
    visible: panel.reveal > 0
    enabled: panel.open
    opacity: panel.reveal
    readonly property real shift: panel.reducedMotion ? 0 : (1 - panel.reveal) * panel.slideDistance
    transform: Translate { x: panel.shift }

    // In with OutCubic and out with InCubic is one motion played both ways.
    NumberAnimation {
        id: slide
        target: panel
        property: "reveal"
    }
    function move() {
        slide.stop()
        slide.to = panel.open ? 1 : 0
        slide.duration = panel.reducedMotion ? 120 : 340
        slide.easing.type = panel.open ? Easing.OutCubic : Easing.InCubic
        slide.start()
        if (!panel.open)
            sortDrop.close()
    }
    onOpenChanged: panel.move()
    Component.onCompleted: if (panel.open) panel.move()

    // ── Pieces ───────────────────────────────────────────────────────────────

    readonly property string glyphFont: Qt.fontFamilies().indexOf("Segoe Fluent Icons") >= 0
                                        ? "Segoe Fluent Icons" : "Segoe MDL2 Assets"

    component Glyph: Text {
        font.family: panel.glyphFont
        font.pixelSize: 12
        color: Theme.textBody
    }

    component CheckRow: Item {
        id: checkRow
        property string label
        property bool checked: false
        signal toggled()

        implicitHeight: Math.max(30, checkLabel.implicitHeight + 10)
        Accessible.role: Accessible.CheckBox
        Accessible.name: checkRow.label
        Accessible.checked: checkRow.checked
        Accessible.onPressAction: checkRow.toggled()

        Rectangle {
            anchors.fill: parent
            radius: 6
            color: Theme.filterRowHover
            opacity: checkArea.containsMouse ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 120 } }
        }
        Rectangle {
            id: tickBox
            x: 8
            anchors.verticalCenter: parent.verticalCenter
            width: 18; height: 18; radius: 5
            color: checkRow.checked ? Theme.accent : Theme.bgSunken
            border.width: 1
            border.color: checkRow.checked || checkArea.containsMouse ? Theme.focusRing : Theme.textMuted
            Behavior on color { ColorAnimation { duration: 120 } }

            Glyph {
                anchors.centerIn: parent
                text: String.fromCharCode(0xE73E)   // checkmark
                color: Theme.textInverse
                scale: checkRow.checked ? 1 : 0.5
                opacity: checkRow.checked ? 1 : 0
                Behavior on scale { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
                Behavior on opacity { NumberAnimation { duration: 100 } }
            }
        }
        Text {
            id: checkLabel
            anchors {
                left: tickBox.right; leftMargin: 10
                right: parent.right; rightMargin: 6
                verticalCenter: parent.verticalCenter
            }
            text: checkRow.label
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
            font.pixelSize: 13
            color: checkRow.checked || checkArea.containsMouse ? Theme.textPrimary : Theme.textBody
        }
        MouseArea {
            id: checkArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: checkRow.toggled()
        }
    }

    // A category: a header that folds the rest away. The content keeps its
    // full height while the box closes over it, so nothing in it is squeezed.
    component Box: Rectangle {
        id: box
        property string title
        property bool collapsed: false
        property real openHeight: 200
        default property alias content: body.data

        readonly property real headerHeight: 40
        property real fold: box.collapsed ? 1 : 0
        Behavior on fold {
            NumberAnimation {
                duration: panel.reducedMotion ? 0 : 240
                easing.type: Easing.InOutCubic
            }
        }

        height: box.headerHeight + (box.openHeight - box.headerHeight) * (1 - box.fold)
        radius: 12
        color: Theme.filterBox
        border.width: 1
        border.color: Theme.filterBoxEdge

        Rectangle {
            anchors.fill: header
            radius: box.radius
            color: Theme.filterRowHover
            opacity: headerArea.containsMouse ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 120 } }
        }
        Item {
            id: header
            width: box.width
            height: box.headerHeight
            Accessible.role: Accessible.Button
            Accessible.name: box.title + (box.collapsed ? ", unfold" : ", fold")
            Accessible.onPressAction: box.collapsed = !box.collapsed

            Text {
                anchors {
                    left: parent.left; leftMargin: 14
                    right: chevron.left; rightMargin: 8
                    verticalCenter: parent.verticalCenter
                }
                text: box.title
                elide: Text.ElideRight
                font.pixelSize: 12; font.bold: true; font.letterSpacing: 1
                color: Theme.textPrimary
            }
            Glyph {
                id: chevron
                anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
                text: String.fromCharCode(0xE70D)   // chevron down
                font.pixelSize: 10
                rotation: 180 * (1 - box.fold)
            }
            MouseArea {
                id: headerArea
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: box.collapsed = !box.collapsed
            }
        }
        Rectangle {
            y: box.headerHeight - 1
            x: 1
            width: box.width - 2
            height: 1
            color: Theme.filterBoxEdge
            opacity: 1 - box.fold
        }
        Item {
            y: box.headerHeight
            width: box.width
            height: box.height - box.headerHeight
            clip: true
            visible: box.fold < 1
            opacity: 1 - box.fold

            Item {
                id: body
                width: parent.width
                height: box.openHeight - box.headerHeight
            }
        }
    }

    // A category's checkboxes. Scrolls by itself when there are more than fit;
    // the wheel goes on to the panel at either end.
    component CheckList: Flickable {
        id: list
        required property string group
        property var options: []

        anchors { fill: parent; leftMargin: 6; topMargin: 6; bottomMargin: 6 }
        clip: true
        contentHeight: rows.height
        interactive: list.contentHeight > list.height
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: VortexScrollBar { }
        WheelScroller { view: list; step: 120; outer: panelWheel }

        Column {
            id: rows
            width: list.width - 14            // the scrollbar's own lane
            Repeater {
                model: list.options
                CheckRow {
                    required property var modelData
                    width: rows.width
                    label: modelData.label
                    checked: panel.filter[list.group].indexOf(modelData.value) >= 0
                    onToggled: panel.filter.toggle(list.group, modelData.value)
                }
            }
        }
    }

    component YearField: Rectangle {
        id: yearField
        property int year: 0
        readonly property bool editing: yearInput.activeFocus
        signal committed(int year)

        // What the box says is what applies, except while it is being typed.
        function show() { yearInput.text = yearField.year > 0 ? yearField.year : "" }
        onYearChanged: if (!yearField.editing) yearField.show()
        Component.onCompleted: yearField.show()

        height: 34; radius: 8
        color: Theme.bgSunken
        border.width: yearField.editing ? 2 : 1
        border.color: yearField.editing ? Theme.focusRing
                    : (yearArea.containsMouse ? Theme.textSecondary : Theme.textMuted)

        MouseArea {
            id: yearArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.IBeamCursor
            onClicked: { yearInput.forceActiveFocus(); yearInput.selectAll() }
        }
        TextInput {
            id: yearInput
            anchors { left: parent.left; right: parent.right; margins: 6; verticalCenter: parent.verticalCenter }
            horizontalAlignment: TextInput.AlignHCenter
            clip: true
            color: Theme.textPrimary
            selectionColor: Theme.accent
            selectedTextColor: Theme.textInverse
            font.pixelSize: 14
            selectByMouse: true
            validator: RegularExpressionValidator { regularExpression: /[0-9]{0,4}/ }

            // Enter and losing the keyboard both end here. Emptied, the box
            // goes back to its end of the range.
            onEditingFinished: {
                if (yearInput.text !== String(yearField.year))
                    yearField.committed(yearInput.text === "" ? 0 : parseInt(yearInput.text, 10))
                yearField.show()
            }
            onAccepted: yearInput.focus = false
            Keys.onEscapePressed: (event) => {
                yearField.show()
                yearInput.focus = false
                event.accepted = true
            }
        }
        // As SearchField.qml: nothing else here takes the keyboard, so a press
        // anywhere outside the box has to let go of it.
        Item {
            parent: yearField.Window.contentItem
            anchors.fill: parent
            z: 1000000
            enabled: yearField.editing
            PointHandler {
                acceptedButtons: Qt.AllButtons
                onActiveChanged: {
                    if (active && !yearField.contains(yearField.mapFromItem(null, point.scenePressPosition)))
                        yearInput.focus = false
                }
            }
        }
    }

    // A pill that opens a list to pick one value from.
    component DropDown: Rectangle {
        id: drop
        property var options: []
        property var value
        signal picked(var value)
        function close() { dropMenu.close() }

        readonly property bool lit: dropArea.containsMouse || dropMenu.shown
        Accessible.role: Accessible.ComboBox
        Accessible.name: "Sort by"
        Accessible.onPressAction: dropMenu.open()
        height: 35; radius: 17
        opacity: drop.enabled ? 1 : 0.4
        Behavior on opacity { NumberAnimation { duration: 150 } }
        color: drop.lit ? Theme.pillOnBoxHover : Theme.pillOnBox
        Behavior on color { ColorAnimation { duration: 150 } }

        Text {
            anchors {
                left: parent.left; leftMargin: 16
                right: dropChevron.left; rightMargin: 8
                verticalCenter: parent.verticalCenter
            }
            text: drop.options.find(option => option.value === drop.value)?.label ?? ""
            elide: Text.ElideRight
            font.pixelSize: 13
            color: Theme.textPrimary
        }
        Glyph {
            id: dropChevron
            anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter }
            text: String.fromCharCode(0xE70D)   // chevron down
            font.pixelSize: 9
            color: drop.lit ? Theme.textPrimary : Theme.textMuted
            rotation: dropMenu.shown ? 180 : 0
            Behavior on color { ColorAnimation { duration: 150 } }
            Behavior on rotation { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
        }
        MouseArea {
            id: dropArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: dropMenu.open()
        }

        Popup {
            id: dropMenu
            property bool shown: false
            property real topInWindow: 0
            onAboutToShow: {
                dropMenu.shown = true
                dropMenu.topInWindow =
                    drop.mapToItem(null, 0, drop.height + 6).y
            }
            onAboutToHide: dropMenu.shown = false

            y: drop.height + 6
            width: drop.width
            padding: 6
            transformOrigin: Popup.Top
            modal: true
            dim: false
            closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

            enter: Transition {
                ParallelAnimation {
                    NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 160; easing.type: Easing.OutCubic }
                    NumberAnimation { property: "scale"; from: 0.94; to: 1; duration: 160; easing.type: Easing.OutCubic }
                }
            }
            exit: Transition {
                ParallelAnimation {
                    NumberAnimation { property: "opacity"; to: 0; duration: 110; easing.type: Easing.InCubic }
                    NumberAnimation { property: "scale"; to: 0.97; duration: 110; easing.type: Easing.InCubic }
                }
            }
            background: Rectangle {
                color: Theme.bgSurface
                radius: 10
                border.color: Theme.borderControl
                border.width: 1
            }
            contentItem: Flickable {
                id: dropFlick
                clip: true
                implicitHeight: Math.min(dropRows.height,
                                         Math.max(144, panel.windowEnd - dropMenu.topInWindow
                                                       - 2 * dropMenu.padding - 12))
                contentHeight: dropRows.height
                interactive: contentHeight > height
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: VortexScrollBar { }
                WheelScroller { view: dropFlick; step: 144 }

                Column {
                    id: dropRows
                    width: dropFlick.width
                    Repeater {
                        model: drop.options
                        Rectangle {
                            id: dropRow
                            required property var modelData
                            readonly property bool active:
                                drop.value === dropRow.modelData.value
                            width: dropRows.width
                            height: 36
                            radius: 6
                            color: dropRowArea.containsMouse ? Theme.bgActive : "transparent"
                            Behavior on color { ColorAnimation { duration: 120 } }

                            Text {
                                anchors { left: parent.left; leftMargin: 12; verticalCenter: parent.verticalCenter }
                                text: dropRow.modelData.label
                                font.pixelSize: 13
                                color: dropRow.active ? Theme.accent
                                     : (dropRowArea.containsMouse ? Theme.textPrimary : Theme.textSecondary)
                            }
                            Glyph {
                                anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                                visible: dropRow.active
                                text: String.fromCharCode(0xE73E)   // checkmark
                                color: Theme.accent
                            }
                            MouseArea {
                                id: dropRowArea
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    drop.picked(dropRow.modelData.value)
                                    dropMenu.close()
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // Which way the sort runs: chevrons down for descending, up for ascending.
    // They turn over from one to the other, whatever changed it.
    component DirectionButton: Rectangle {
        id: direction
        property bool descending: false
        signal clicked()

        width: 35; height: 35; radius: Theme.hoverRadius
        Accessible.role: Accessible.Button
        Accessible.name: direction.descending ? "Sort ascending" : "Sort descending"
        Accessible.onPressAction: direction.clicked()
        opacity: direction.enabled ? 1 : 0.4
        Behavior on opacity { NumberAnimation { duration: 150 } }
        color: directionArea.containsMouse ? Theme.pillOnBoxHover : Theme.pillOnBox
        Behavior on color { ColorAnimation { duration: 150 } }

        Shape {
            anchors.centerIn: parent
            width: 14; height: 16
            preferredRendererType: Shape.CurveRenderer
            rotation: direction.descending ? 0 : 180
            Behavior on rotation {
                NumberAnimation {
                    duration: panel.reducedMotion ? 0 : 320
                    easing.type: Easing.InOutCubic
                }
            }

            ShapePath {
                strokeWidth: -1
                fillColor: Theme.textPrimary
                PathSvg { path: "M0 0 L7 5.5 L14 0 V4.2 L7 9.7 L0 4.2 Z" }
            }
            ShapePath {
                strokeWidth: -1
                fillColor: Theme.textPrimary
                PathSvg { path: "M0 6.3 L7 11.8 L14 6.3 V10.5 L7 16 L0 10.5 Z" }
            }
        }
        MouseArea {
            id: directionArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: direction.clicked()
        }
    }

    // ── The panel ────────────────────────────────────────────────────────────

    // Frosted glass, the same recipe as TileMenu: the page under the panel,
    // blurred. The capture reaches a blur radius past every edge (a blur's rim
    // samples beyond what it blurs) and is cut back to the rounded shape. It
    // follows the slide, so the covers stay put while the panel moves over them.
    Rectangle {
        id: glassMask
        anchors.fill: parent
        radius: 18
        visible: false
        layer.enabled: glass.visible
    }
    Item {
        id: glass
        readonly property real pad: glassBlur.blurMax
        anchors.fill: parent
        visible: panel.visible && panel.backdropItem !== null
        layer.enabled: glass.visible
        layer.effect: MultiEffect {
            maskEnabled: true
            maskSource: glassMask
        }

        // The capture is of the page's content only, so without the window's
        // own colour the sharp covers would show through the blur.
        Rectangle { anchors.fill: parent; color: Theme.bgWindow }

        ShaderEffectSource {
            id: glassSource
            x: -glass.pad; y: -glass.pad
            width: glass.width + 2 * glass.pad
            height: glass.height + 2 * glass.pad
            visible: false
            sourceItem: panel.backdropItem
            sourceRect: Qt.rect(panel.backdropAt.x + panel.shift - glass.pad,
                                panel.backdropAt.y - glass.pad,
                                glassSource.width, glassSource.height)
            live: glass.visible
        }
        MultiEffect {
            id: glassBlur
            anchors.fill: glassSource
            source: glassSource
            autoPaddingEnabled: false
            blurEnabled: true
            blur: 1.0
            blurMax: 32
        }
    }

    Rectangle {
        anchors.fill: parent
        radius: 18
        color: Theme.filterPanel
        border.width: 1
        border.color: Theme.filterBoxEdge
    }

    // The cards underneath get none of the pointer: no hover, no click, no
    // wheel.
    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.AllButtons
        onWheel: (wheel) => panelWheel.take(wheel)
    }

    Flickable {
        id: flick
        anchors { fill: parent; margins: 1 }
        clip: true
        contentHeight: layout.height + 2 * layout.pad
        interactive: flick.contentHeight > flick.height
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: VortexScrollBar { }
        WheelScroller { id: panelWheel; view: flick; step: 160 }

        Item {
            id: layout
            readonly property real pad: 16
            readonly property real gap: 14
            // Four boxes across, two in a narrow window.
            readonly property bool wide: layout.width >= 600
            readonly property int columns: layout.wide ? 4 : 2
            readonly property real column: (layout.width - layout.gap * (layout.columns - 1)) / layout.columns
            readonly property real below: Math.max(sortBox.height, modeBox.height) + layout.gap
            // The tall boxes reach the panel's bottom edge, down to a height
            // still worth scrolling in; past that the panel itself scrolls.
            readonly property real tall:
                Math.max(260, flick.height - 2 * layout.pad - sortBox.height - layout.gap)

            x: layout.pad
            y: layout.pad
            width: flick.width - 2 * layout.pad
            height: Math.max(genreBox.y + genreBox.height, platformBox.y + platformBox.height,
                             libraryBox.y + libraryBox.height,
                             // Room for the reset button under the box in its corner.
                             yearBox.y + yearBox.height + layout.gap + resetButton.height)

            Rectangle {
                id: sortBox
                width: layout.wide ? (layout.width - layout.gap) * 0.6 : layout.column
                height: sortColumn.height + 26
                radius: 12
                color: Theme.filterBox
                border.width: 1
                border.color: Theme.filterBoxEdge

                Column {
                    id: sortColumn
                    x: 14; y: 14
                    width: sortBox.width - 28
                    spacing: 10

                    // On one line, or with the label above where that would
                    // leave the drop-down no room.
                    Flow {
                        id: sortLine
                        readonly property bool oneLine: sortColumn.width > 300
                        width: parent.width
                        spacing: 10

                        Text {
                            id: sortLabel
                            height: sortLine.oneLine ? 35 : implicitHeight
                            width: sortLine.oneLine ? implicitWidth : sortLine.width
                            verticalAlignment: Text.AlignVCenter
                            text: "SORT BY"
                            font.pixelSize: 12; font.bold: true; font.letterSpacing: 1
                            color: Theme.textPrimary
                        }

                        DropDown {
                            id: sortDrop
                            width: sortLine.width - directionButton.width - sortLine.spacing
                                   - (sortLine.oneLine ? sortLabel.width + sortLine.spacing : 0)
                            options: panel.filter.sortOptions
                            value: panel.filter.sortBy
                            onPicked: (value) => panel.filter.sortBy = value
                        }
                        // Nothing to turn round while nothing is sorted.
                        DirectionButton {
                            id: directionButton
                            enabled: panel.filter.sorted
                            descending: panel.filter.descending
                            onClicked: panel.filter.descending = !panel.filter.descending
                        }
                    }

                    Column {
                        x: -8
                        width: parent.width + 8
                        // Makes this box, and with it Game Mode beside it, tall
                        // enough for all six of IGDB's modes.
                        spacing: 3
                        Repeater {
                            model: panel.filter.statusOptions
                            CheckRow {
                                required property var modelData
                                width: parent.width
                                label: modelData.label
                                checked: panel.filter.status.indexOf(modelData.value) >= 0
                                onToggled: panel.filter.toggle("status", modelData.value)
                            }
                        }
                    }
                }
            }

            Box {
                id: modeBox
                x: sortBox.width + layout.gap
                width: layout.width - modeBox.x
                openHeight: sortBox.height
                title: "GAME MODE"
                CheckList { group: "modes"; options: panel.filter.modeOptions }
            }

            Box {
                id: genreBox
                y: layout.below
                width: layout.column
                openHeight: layout.tall
                title: "GENRE"
                CheckList { group: "genres"; options: panel.filter.genreOptions }
            }
            Box {
                id: platformBox
                x: layout.column + layout.gap
                y: layout.below
                width: layout.column
                openHeight: layout.tall
                title: "PLATFORM"
                CheckList { group: "platforms"; options: panel.filter.platformOptions }
            }
            Box {
                id: libraryBox
                x: layout.wide ? 2 * (layout.column + layout.gap) : 0
                y: layout.wide ? layout.below : genreBox.y + genreBox.height + layout.gap
                width: layout.column
                openHeight: layout.tall
                title: "LIBRARY"
                CheckList { group: "libraries"; options: panel.filter.libraryOptions }
            }
            Box {
                id: yearBox
                x: layout.wide ? 3 * (layout.column + layout.gap) : layout.column + layout.gap
                y: layout.wide ? layout.below : platformBox.y + platformBox.height + layout.gap
                width: layout.column
                openHeight: yearBox.headerHeight + 100
                title: "RELEASE YEAR"

                Item {
                    anchors { fill: parent; margins: 14 }
                    enabled: panel.filter.yearMax > panel.filter.yearMin
                    opacity: enabled ? 1 : 0.4

                    YearField {
                        id: fromField
                        width: (parent.width - 24) / 2
                        year: panel.filter.fromYear
                        onCommitted: (year) => panel.filter.setFrom(year)
                    }
                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: fromField.height / 2
                        width: 10; height: 1
                        color: Theme.textSecondary
                    }
                    YearField {
                        id: toField
                        anchors.right: parent.right
                        width: fromField.width
                        year: panel.filter.toYear
                        // Emptied: the newest year.
                        onCommitted: (year) => panel.filter.setTo(year > 0 ? year : panel.filter.yearMax)
                    }

                    // Drawn straight from the filter, so the knobs, the boxes and
                    // the grid cannot disagree. Not a RangeSlider: with both knobs
                    // on one year that picks one of them on the press, which may be
                    // the one with nowhere to go. This waits for the drag to say.
                    Item {
                        id: yearSlider
                        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                        height: 24

                        readonly property real span: Math.max(1, panel.filter.yearMax - panel.filter.yearMin)
                        readonly property real reach: yearSlider.width - fromKnob.width
                        // How far along the line a year is, 0 to 1.
                        function place(year) {
                            return (year - panel.filter.yearMin) / yearSlider.span
                        }

                        Rectangle {
                            x: 8
                            anchors.verticalCenter: parent.verticalCenter
                            width: yearSlider.reach
                            height: 4; radius: 2
                            color: Theme.bgSwitchHandle
                            Rectangle {
                                x: fromKnob.x
                                width: toKnob.x - fromKnob.x
                                height: parent.height; radius: 2
                                color: Theme.accent
                            }
                        }
                        YearKnob {
                            id: fromKnob
                            held: yearDrag.knob === fromKnob
                            at: fromKnob.held ? yearDrag.heldAt : yearSlider.place(panel.filter.fromYear)
                            gliding: !yearDrag.following
                            x: fromKnob.at * yearSlider.reach
                            near: yearDrag.nearest === fromKnob
                        }
                        YearKnob {
                            id: toKnob
                            held: yearDrag.knob === toKnob
                            at: toKnob.held ? yearDrag.heldAt : yearSlider.place(panel.filter.toYear)
                            gliding: !yearDrag.following
                            x: toKnob.at * yearSlider.reach
                            near: yearDrag.nearest === toKnob
                        }

                        MouseArea {
                            id: yearDrag
                            anchors.fill: parent
                            hoverEnabled: true
                            preventStealing: true
                            cursorShape: Qt.PointingHandCursor

                            // The knob being dragged, null until that is known.
                            property Item knob: null
                            // Where it is, 0 to 1: under the pointer, between years
                            // too. It settles on its year when let go.
                            property real heldAt: 0
                            // Off before the knob is let go, so that it glides.
                            property bool following: false
                            property real pointerX: 0
                            property real pressX: 0
                            // Between the pointer and the middle of that knob, so
                            // it does not jump to the pointer when picked up. From
                            // further off, it runs out and brings the knob along.
                            property real grip: 0
                            onGripChanged: yearDrag.follow()
                            NumberAnimation {
                                id: gripRun
                                target: yearDrag
                                property: "grip"
                                to: 0
                                duration: panel.reducedMotion ? 0 : 180
                                easing.type: Easing.OutCubic
                            }
                            readonly property Item nearest: !yearDrag.containsMouse || yearDrag.pressed ? null
                                : yearDrag.pick(yearDrag.mouseX)

                            function middle(item) { return item.x + item.width / 2 }
                            function pick(x) {
                                const left = Math.abs(x - yearDrag.middle(fromKnob))
                                const right = Math.abs(x - yearDrag.middle(toKnob))
                                if (left !== right)
                                    return left < right ? fromKnob : toKnob
                                return x < yearDrag.middle(fromKnob) ? fromKnob
                                     : x > yearDrag.middle(toKnob) ? toKnob : null
                            }
                            function hold(item, grabbedAt) {
                                yearDrag.heldAt = item.at
                                yearDrag.following = true
                                yearDrag.knob = item
                                yearDrag.grip = grabbedAt - yearDrag.middle(item)
                                panel.filter.sliding = true
                            }
                            function follow() {
                                if (!yearDrag.knob)
                                    return
                                const from = yearDrag.knob === fromKnob
                                const low = from ? 0 : yearSlider.place(panel.filter.fromYear)
                                const high = from ? yearSlider.place(panel.filter.toYear) : 1
                                const at = (yearDrag.pointerX - yearDrag.grip - fromKnob.width / 2)
                                           / yearSlider.reach
                                yearDrag.heldAt = Math.max(low, Math.min(at, high))
                                const year = Math.round(panel.filter.yearMin
                                                        + yearDrag.heldAt * yearSlider.span)
                                if (from)
                                    panel.filter.setFrom(year)
                                else
                                    panel.filter.setTo(year)
                            }
                            function drop() {
                                // Let go on the way to the pointer: it still goes there.
                                if (gripRun.running) {
                                    gripRun.stop()
                                    yearDrag.following = false
                                    yearDrag.grip = 0
                                }
                                yearDrag.following = false
                                yearDrag.knob = null
                                panel.filter.sliding = false
                            }

                            onPressed: (mouse) => {
                                gripRun.stop()
                                yearDrag.pressX = mouse.x
                                yearDrag.pointerX = mouse.x
                                const item = yearDrag.pick(mouse.x)
                                const off = mouse.x - yearDrag.middle(item || fromKnob)
                                if (Math.abs(off) > fromKnob.width / 2 + 3) {
                                    // On the line: the nearer knob comes here.
                                    yearDrag.hold(item, mouse.x)
                                    gripRun.start()
                                } else if (item && fromKnob.x !== toKnob.x) {
                                    yearDrag.hold(item, mouse.x)
                                }
                                // Else one on the other: whichever way it goes.
                            }
                            onPositionChanged: (mouse) => {
                                if (!yearDrag.pressed)
                                    return
                                yearDrag.pointerX = mouse.x
                                if (!yearDrag.knob) {
                                    const left = mouse.x < yearDrag.pressX
                                    if (Math.abs(mouse.x - yearDrag.pressX) < 3)
                                        return
                                    // From where the wait ended, or it would start
                                    // with a hop.
                                    yearDrag.hold(left ? fromKnob : toKnob,
                                                  yearDrag.pressX + (left ? -3 : 3))
                                }
                                yearDrag.follow()
                            }
                            onReleased: yearDrag.drop()
                            onCanceled: yearDrag.drop()
                        }
                    }
                }
            }
        }
    }

    // Over the boxes in the corner, wherever they are scrolled to. Dimmed while
    // there is nothing to put back.
    Rectangle {
        id: resetButton
        readonly property bool ready: !panel.filter.untouched
        readonly property bool lit: resetButton.ready && resetArea.containsMouse
        property color ink: resetButton.lit ? Theme.textInverse : Theme.textPrimary
        Behavior on ink { ColorAnimation { duration: 150 } }

        Accessible.role: Accessible.Button
        Accessible.name: "Reset"
        Accessible.onPressAction: panel.filter.reset()

        anchors { right: parent.right; bottom: parent.bottom; margins: 17 }
        width: resetRow.width + 40
        height: 40; radius: 20
        color: resetButton.lit ? Theme.accent : Theme.bgRaised
        Behavior on color { ColorAnimation { duration: 150 } }

        Row {
            id: resetRow
            anchors.centerIn: parent
            spacing: 8
            opacity: resetButton.ready ? 1 : 0.55
            Behavior on opacity { NumberAnimation { duration: 150 } }

            // A circular arrow, drawn so that it takes the text's colour.
            Shape {
                anchors.verticalCenter: parent.verticalCenter
                width: 16; height: 16
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeColor: resetButton.ink
                    strokeWidth: 1.78
                    fillColor: "transparent"
                    capStyle: ShapePath.RoundCap
                    joinStyle: ShapePath.RoundJoin
                    PathSvg { path: "M15.05 7.09 A7.11 7.11 0 1 1 13.64 3.66 M13.78 0.89 V3.56 H11.11" }
                }
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: "Reset"
                font.pixelSize: 15; font.bold: true
                color: resetButton.ink
            }
        }
        // Always takes the press: a year still being typed is only committed
        // by it, and what is under the button must not get it.
        MouseArea {
            id: resetArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: resetButton.ready ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: panel.filter.reset()
            onWheel: (wheel) => panelWheel.take(wheel)
        }
    }

    component YearKnob: Rectangle {
        id: knob
        property bool held: false
        property bool near: false
        // Along the line, 0 to 1. Glides to a year it is given -- let go,
        // typed or reset -- and stays under the pointer while held.
        property real at: 0
        property bool gliding: true
        Behavior on at {
            enabled: knob.gliding && !panel.reducedMotion
            NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
        }
        anchors.verticalCenter: parent.verticalCenter
        width: 16; height: 16; radius: 8
        color: knob.held ? Theme.bgPressed : Theme.accent
        border.width: 3
        border.color: Theme.bgInert
        scale: knob.held || knob.near ? 1.2 : 1
        Behavior on scale { NumberAnimation { duration: 120 } }
    }
}
