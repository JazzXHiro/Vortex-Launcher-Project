pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtMultimedia
import Vortex

// One Steam trailer, streamed and played in place on the details page.
//
// Lives only while the page's trailer lightbox is open: BrowseDetails' Loader
// destroys it on close, which stops the stream and frees the decoder, so a
// closed page holds no video memory. The stream is Steam's HLS one, served
// through TrailerPlaylistServer (see trailer_playlist_server.h).
//
// FFmpeg cannot seek those streams in place, so a seek reloads the stream from
// the chunk holding the moment wanted (api.trailerSeek) and the player counts
// on from that chunk's start: offsetMs plus the stream's own position. Seeks
// land on chunk boundaries, three seconds apart.
Item {
    id: player

    property url source
    property bool startMuted: false
    // The bridge, for trailerSeek(). Without it, seeking falls back to the
    // player's own, which is right for a plain mp4.
    property var api: null

    // Whether the trailer is full screen, set by TrailerLightbox; the button
    // and a double-click ask it to change through fullscreenRequested.
    property bool fullscreen: false
    signal fullscreenRequested(bool on)

    readonly property bool playing: mediaPlayer.playbackState === MediaPlayer.PlayingState
    property string errorText: ""

    // Where the playing stream starts in the trailer, and the trailer's full
    // length once a seek has told us (a stream starting part-way only knows
    // its own remainder).
    property real offsetMs: 0
    property real totalMs: 0
    readonly property real positionMs: player.offsetMs + mediaPlayer.position
    readonly property real durationMs: player.totalMs > 0 ? player.totalMs
                                                          : player.offsetMs + mediaPlayer.duration

    // Windows' own icon font, as BrowseDetails uses for its clock.
    readonly property string iconFont:
        Qt.fontFamilies().indexOf("Segoe Fluent Icons") >= 0
            ? "Segoe Fluent Icons" : "Segoe MDL2 Assets"

    function togglePlay() {
        player.showControls()
        if (player.playing) mediaPlayer.pause()
        else if (mediaPlayer.mediaStatus === MediaPlayer.EndOfMedia) player.seekTo(0)
        else mediaPlayer.play()
    }

    // Whether to show the loading ripple. Not taken from mediaStatus: the FFmpeg
    // backend reports BufferingMedia on these streams for seconds after the
    // picture is already moving. Instead: from a load until its first frame
    // reaches the screen, and after that only while playback stops advancing.
    property bool awaitingFrame: true
    property bool stalled: false
    property real lastPosition: -1
    readonly property bool loading: player.errorText === ""
                                    && mediaPlayer.mediaStatus !== MediaPlayer.EndOfMedia
                                    && (player.awaitingFrame || player.stalled)

    function load(url, play) {
        player.errorText = ""
        mediaPlayer.source = ""
        mediaPlayer.source = url
        // After the source swap, so the blank frame clearing the old source
        // does not count as the new one's first.
        player.awaitingFrame = true
        player.stalled = false
        player.lastPosition = -1
        if (play) mediaPlayer.play()
        else mediaPlayer.pause()
    }

    function seekTo(ms) {
        const jump = player.api ? player.api.trailerSeek(player.source.toString(), ms) : null
        if (!jump || !jump.url) {
            mediaPlayer.setPosition(ms - player.offsetMs)
            return
        }
        const resume = player.playing || mediaPlayer.mediaStatus === MediaPlayer.EndOfMedia
        player.offsetMs = jump.offsetMs
        player.totalMs = jump.durationMs
        player.load(jump.url, resume)
    }

    // Quality. The heights this trailer comes in and the one now playing, as
    // the server last said (api.trailerQualities); empty for a plain mp4,
    // which has no menu. The chosen quality (0 for Auto) lives in the bridge,
    // so it carries over to the next trailer and the next run.
    property var qualityInfo: ({ heights: [], playing: 0 })
    property bool qualityMenuOpen: false
    readonly property int chosenQuality: player.api ? player.api.trailerQuality : 0

    function refreshQualities() {
        const info = player.api ? player.api.trailerQualities(player.source.toString()) : null
        player.qualityInfo = info && info.heights ? info : { heights: [], playing: 0 }
    }

    function qualityLabel(height) {
        return height > 0 ? height + "p" : "Auto"
    }

    // Whether `height` (0 for Auto) is the menu's ticked row. A fixed quality
    // this trailer does not have plays the nearest below it, so that one.
    function qualityTicked(height) {
        if (player.chosenQuality === 0)
            return height === 0
        if (player.qualityInfo.heights.indexOf(player.chosenQuality) >= 0)
            return height === player.chosenQuality
        return height === player.qualityInfo.playing
    }

    // Takes effect on the stream's next open, so reload in place: from the
    // chunk holding the current moment, as a seek does.
    function chooseQuality(height) {
        player.qualityMenuOpen = false
        if (!player.api || height === player.chosenQuality)
            return
        player.api.setTrailerQuality(height)
        player.seekTo(player.positionMs)
    }

    // The server knows which variant it served once the stream is moving.
    onAwaitingFrameChanged: if (!player.awaitingFrame) player.refreshQualities()

    function timeLabel(ms) {
        const total = Math.max(0, Math.floor(ms / 1000))
        const seconds = total % 60
        return Math.floor(total / 60) + ":" + (seconds < 10 ? "0" : "") + seconds
    }

    // A new trailer starts from the top, playing.
    onSourceChanged: {
        player.offsetMs = 0
        player.totalMs = 0
        player.qualityMenuOpen = false
        player.qualityInfo = { heights: [], playing: 0 }
        player.load(player.source, true)
    }
    // The initial source may or may not have come through onSourceChanged.
    Component.onCompleted: if (mediaPlayer.source.toString() === "") player.load(player.source, true)

    MediaPlayer {
        id: mediaPlayer
        videoOutput: video
        audioOutput: AudioOutput {
            id: audio
            muted: player.startMuted
            volume: 0.8
        }
        onErrorOccurred: (error, errorString) => player.errorText = errorString
        onPositionChanged: {
            player.stalled = false
            player.stallTicks = 0
        }
        // Paused on a load (a seek while paused): no frame may come until
        // play, but the stream is ready, so there is nothing to wait for.
        onMediaStatusChanged: {
            if (!player.playing && (mediaStatus === MediaPlayer.LoadedMedia
                                    || mediaStatus === MediaPlayer.BufferedMedia))
                player.awaitingFrame = false
        }
    }

    VideoOutput {
        id: video
        anchors.fill: parent
        fillMode: VideoOutput.PreserveAspectFit
    }

    Connections {
        target: video.videoSink
        function onVideoFrameChanged() { player.awaitingFrame = false }
    }

    // Stuck long enough to be worth a reload: if the connection measured
    // since this stream started cannot carry its quality any more, carry on
    // from the same chunk in one it can (the server picks it). A reload costs
    // a moment, so not when the quality would stay the same.
    function stepDown() {
        if (!player.api)
            return
        const jump = player.api.trailerSeek(player.source.toString(), player.positionMs)
        if (!jump || !jump.url || !jump.downgrade)
            return
        player.offsetMs = jump.offsetMs
        player.totalMs = jump.durationMs
        player.load(jump.url, true)
    }

    // Playing but the position has not moved for a while: the stream ran dry.
    property int stallTicks: 0
    Timer {
        interval: 700
        repeat: true
        running: player.playing && !player.awaitingFrame
        onRunningChanged: {
            player.lastPosition = -1
            player.stallTicks = 0
        }
        onTriggered: {
            player.stalled = mediaPlayer.position === player.lastPosition
            player.stallTicks = player.stalled ? player.stallTicks + 1 : 0
            player.lastPosition = mediaPlayer.position
            if (player.stallTicks >= 3) {
                player.stallTicks = 0
                player.stepDown()
            }
        }
    }

    // Where the picture is drawn inside the player, letterboxed to its aspect.
    // The whole player until the first frame says how big the video is.
    readonly property rect picture: video.contentRect.width > 0 && video.contentRect.height > 0
                                    ? video.contentRect : Qt.rect(0, 0, player.width, player.height)

    // Click toggles playback, double-click full screen. Also what keeps a
    // click on the video from reaching the lightbox's backdrop, which would
    // close it.
    MouseArea {
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        // With the quality menu open, a click on the picture only closes it.
        onClicked: {
            if (player.qualityMenuOpen) player.qualityMenuOpen = false
            else player.togglePlay()
        }
        // The first click of the pair already toggled playback; undo it.
        onDoubleClicked: {
            player.togglePlay()
            player.fullscreenRequested(!player.fullscreen)
        }
    }

    // Controls show while the pointer moves over the player, and hide with the
    // pointer once it has rested, on the bar as much as on the picture. They
    // stay while paused, while the quality menu is open and during a drag.
    property bool controlsShown: true
    readonly property bool controlsHeld: !player.playing || player.qualityMenuOpen
                                         || seek.pressed || volume.pressed
    readonly property bool controlsVisible: player.controlsShown || player.controlsHeld

    function showControls() {
        player.controlsShown = true
        if (hideTimer.running) hideTimer.restart()
    }

    HoverHandler {
        id: hover
        property point last: Qt.point(-1, -1)
        // Qt repeats hover events for a resting pointer when items under it
        // change, so only a new position counts as movement.
        onPointChanged: {
            const at = hover.point.scenePosition
            if (at.x === hover.last.x && at.y === hover.last.y)
                return
            hover.last = Qt.point(at.x, at.y)
            player.showControls()
        }
    }
    Timer {
        id: hideTimer
        interval: 2500
        running: player.controlsShown && !player.controlsHeld
        onTriggered: player.controlsShown = false
    }

    Ripple {
        anchors.centerIn: parent
        width: 56; height: 56
        visible: player.loading
        color: Theme.textMuted
    }

    Text {
        anchors.centerIn: parent
        width: parent.width * 0.6
        visible: player.errorText !== ""
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        text: "This trailer couldn't be played.\n" + player.errorText
        color: Theme.textMuted
        font.pixelSize: 14
    }

    component IconButton: Rectangle {
        id: iconButton
        property string glyph
        // Highlighted as if hovered, while what it opens is showing.
        property bool active: false
        signal clicked()
        width: 36; height: 36; radius: 8
        color: iconButton.active || iconArea.containsMouse ? Theme.bgEmphasis : "transparent"
        Behavior on color { ColorAnimation { duration: 120 } }
        Text {
            anchors.centerIn: parent
            text: iconButton.glyph
            font.family: player.iconFont
            font.pixelSize: 16
            color: Theme.textPrimary
        }
        MouseArea {
            id: iconArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: iconButton.clicked()
        }
    }

    component BarSlider: Slider {
        id: barSlider
        padding: 0
        implicitHeight: 20
        background: Rectangle {
            x: barSlider.leftPadding
            y: barSlider.topPadding + (barSlider.availableHeight - height) / 2
            width: barSlider.availableWidth
            height: 4; radius: 2
            color: Theme.borderControl
            Rectangle {
                width: barSlider.visualPosition * parent.width
                height: parent.height; radius: 2
                color: Theme.textPrimary
            }
        }
        handle: Rectangle {
            x: barSlider.leftPadding + barSlider.visualPosition * (barSlider.availableWidth - width)
            y: barSlider.topPadding + (barSlider.availableHeight - height) / 2
            width: 12; height: 12; radius: 6
            color: Theme.textPrimary
            visible: barSlider.hovered || barSlider.pressed
        }
        HoverHandler { cursorShape: Qt.PointingHandCursor }
    }

    // ── Control bar ─────────────────────────────────────────────────────────
    // As wide as the picture and along its bottom edge, not the player's.
    Rectangle {
        id: bar
        x: player.picture.x
        y: player.picture.y + player.picture.height - bar.height
        width: player.picture.width
        height: 52
        radius: 10
        color: Theme.overlayStrong
        opacity: player.controlsVisible ? 1.0 : 0.0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }

        // Keeps clicks on the bar from toggling playback underneath.
        MouseArea { anchors.fill: parent }

        Row {
            id: leftControls
            anchors { left: parent.left; leftMargin: 8; verticalCenter: parent.verticalCenter }
            spacing: 4

            // Play / Pause
            IconButton {
                glyph: player.playing ? "" : ""
                onClicked: player.togglePlay()
            }

            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: player.timeLabel(player.positionMs) + " / " + player.timeLabel(player.durationMs)
                color: Theme.textBody
                font.pixelSize: 12
                font.features: { "tnum": 1 }
            }
        }

        BarSlider {
            id: seek
            anchors { left: leftControls.right; right: rightControls.left; verticalCenter: parent.verticalCenter
                      leftMargin: 14; rightMargin: 14 }
            from: 0
            to: Math.max(1, player.durationMs)
            enabled: player.durationMs > 0
            // Follows playback except while being dragged, so the handle does
            // not fight the hand moving it.
            Binding on value {
                when: !seek.pressed
                value: player.positionMs
                restoreMode: Binding.RestoreNone
            }
            // Seeks once, on release: each seek reloads the stream, so one
            // per pixel of a drag would never let it play.
            onPressedChanged: if (!seek.pressed) player.seekTo(seek.value)
        }

        Row {
            id: rightControls
            anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
            spacing: 6

            // Volume / Mute
            IconButton {
                glyph: audio.muted || audio.volume === 0 ? "" : ""
                onClicked: audio.muted = !audio.muted
            }

            BarSlider {
                id: volume
                anchors.verticalCenter: parent.verticalCenter
                width: 90
                from: 0; to: 1
                value: audio.muted ? 0 : audio.volume
                onMoved: {
                    audio.volume = value
                    audio.muted = value === 0
                }
            }

            // Quality settings. Only for a stream that comes in several.
            IconButton {
                id: qualityButton
                glyph: ""   // Setting
                visible: player.qualityInfo.heights.length > 0
                active: player.qualityMenuOpen
                onClicked: {
                    if (!player.qualityMenuOpen)
                        player.refreshQualities()
                    player.qualityMenuOpen = !player.qualityMenuOpen
                }
            }

            // Full screen / Back to window
            IconButton {
                glyph: player.fullscreen ? "" : ""
                onClicked: player.fullscreenRequested(!player.fullscreen)
            }
        }
    }

    // ── Quality menu ────────────────────────────────────────────────────────
    // Opens above the bar's gear: Auto, then every height the trailer comes in.
    Rectangle {
        id: qualityMenu
        visible: player.qualityMenuOpen && qualityButton.visible
        anchors { right: bar.right; bottom: bar.top; rightMargin: 12; bottomMargin: 8 }
        width: 180
        height: menuColumn.implicitHeight + 12
        radius: 10
        color: Theme.overlayMenu
        border.color: Theme.borderControl
        border.width: 1

        // Keeps clicks between the rows from reaching the video underneath.
        MouseArea { anchors.fill: parent }

        Column {
            id: menuColumn
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 6 }
            spacing: 2

            Repeater {
                model: [0].concat(player.qualityInfo.heights)
                delegate: Rectangle {
                    id: qualityRow
                    required property int modelData
                    readonly property bool ticked: player.qualityTicked(qualityRow.modelData)

                    width: menuColumn.width
                    height: 32
                    radius: 6
                    color: rowArea.containsMouse ? Theme.bgEmphasis : "transparent"
                    Behavior on color { ColorAnimation { duration: 120 } }

                    Text {
                        id: tick
                        anchors { left: parent.left; leftMargin: 10; verticalCenter: parent.verticalCenter }
                        width: 16
                        text: ""   // CheckMark
                        visible: qualityRow.ticked
                        font.family: player.iconFont
                        font.pixelSize: 12
                        color: Theme.textPrimary
                    }
                    Text {
                        anchors { left: tick.right; leftMargin: 8; verticalCenter: parent.verticalCenter }
                        text: player.qualityLabel(qualityRow.modelData)
                        color: qualityRow.ticked ? Theme.textPrimary : Theme.textBody
                        font.pixelSize: 13
                        font.weight: qualityRow.ticked ? Font.DemiBold : Font.Normal
                    }
                    // Auto says what it is playing right now.
                    Text {
                        anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                        visible: qualityRow.modelData === 0 && player.chosenQuality === 0
                                 && player.qualityInfo.playing > 0
                        text: player.qualityInfo.playing + "p"
                        color: Theme.textMuted
                        font.pixelSize: 12
                        font.features: { "tnum": 1 }
                    }
                    MouseArea {
                        id: rowArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: player.chooseQuality(qualityRow.modelData)
                    }
                }
            }
        }
    }

    // Hides the pointer with the controls. On top of everything, so that it
    // wins over the bar's own pointer shapes; it takes no clicks.
    MouseArea {
        anchors.fill: parent
        visible: !player.controlsVisible
        acceptedButtons: Qt.NoButton
        cursorShape: Qt.BlankCursor
    }
}
