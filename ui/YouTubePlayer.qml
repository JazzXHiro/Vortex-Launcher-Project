import QtQuick
import QtWebView
import Vortex

// One IGDB trailer, played through YouTube's own embedded player -- the
// fallback for a game Steam has no trailers for.
//
// Played in Qt WebView, which on Windows is Edge's WebView2 (main_ui.cpp
// picks the backend), not in Qt WebEngine. Qt's prebuilt WebEngine has no
// H.264 or AAC, and YouTube offers a browser without them nothing above 360p:
// the server itself withholds the HD streams, so no amount of claiming support
// from the page gets them back. WebView2 is the system's Edge, which has both,
// and gets the full ladder up to 1080p.
//
// The player page is youtube_player.html, served from loopback by the trailer
// server (see TrailerPlaylistServer::youtubePageUrl for why it cannot simply
// be loadHtml'd).
//
// WebView2 draws in a native window of its own, above the whole QML scene in
// its rectangle: nothing in QML can paint over the video. The error screen
// below therefore hides the view rather than covering it.
//
// The Edge processes exist only while the page's trailer lightbox shows a
// YouTube video: TrailerLightbox's Loader creates this on that click and
// destroys it on close. Nothing autoplays it.
Item {
    id: youtube

    property var api: vortexApi
    property string videoId
    property bool startMuted: false

    // Whether the trailer is full screen, set by TrailerLightbox. Nothing in
    // QML can draw over the video, so the way in from the mouse is YouTube's
    // own full-screen button: the page going full screen is noticed by the
    // poll below and asked for through fullscreenRequested, and the page
    // leaving it (its button, or Esc) asks to come back. Leaving from this
    // side (F, the pad's Back) takes the page out of it too.
    property bool fullscreen: false
    signal fullscreenRequested(bool on)
    // The page's own full-screen state, as last polled.
    property bool pageFullscreen: false

    onFullscreenChanged: {
        if (!youtube.fullscreen && youtube.pageFullscreen)
            view.runJavaScript("window.vortexExitFullscreen && window.vortexExitFullscreen()")
    }

    // YouTube's error code (2, 5, 100, 101, 150, 153 -- 101 and 150 are "the
    // owner does not allow embedding"), or -1 for a page that would not load.
    // 0 is fine.
    property int errorCode: 0

    readonly property string watchUrl: "https://www.youtube.com/watch?v=" + youtube.videoId

    // Where the page is served, fetched once: the server's port is fixed for
    // the run.
    readonly property string pageUrl: youtube.api ? youtube.api.youtubePageUrl() : ""

    function togglePlay() {
        view.runJavaScript("window.vortexToggle && window.vortexToggle()")
    }

    function load() {
        youtube.errorCode = 0
        // A new page starts out of full screen; the app's own stays as it is.
        youtube.pageFullscreen = false
        if (youtube.videoId === "")
            return
        if (youtube.pageUrl === "") {
            youtube.errorCode = -1
            return
        }
        view.url = youtube.pageUrl + "?v=" + encodeURIComponent(youtube.videoId)
                   + (youtube.startMuted ? "&m=1" : "")
    }

    onVideoIdChanged: youtube.load()
    Component.onCompleted: youtube.load()

    WebView {
        id: view
        anchors.fill: parent
        // A native window ignores the QML stacking order, so it is hidden
        // outright while the error screen shows.
        visible: youtube.errorCode === 0

        onLoadingChanged: (request) => {
            const url = request.url.toString()
            const ours = url === "" || url === "about:blank" || url.startsWith(youtube.pageUrl)
            // Anything else reaching the top frame is the player trying to
            // leave -- the YouTube logo, the title, "watch on YouTube" -- and
            // goes to the browser instead, with the trailer put back.
            if (!ours && request.status === WebView.LoadStartedStatus) {
                view.stop()
                Qt.openUrlExternally(request.url)
                youtube.load()
                return
            }
            if (ours && request.status === WebView.LoadFailedStatus)
                youtube.errorCode = -1
        }
    }

    // The page has no way to call out (Qt's WebView2 backend reports no title
    // changes), so its error and full-screen state are asked for. Cheap: two
    // tiny scripts a quarter second, and only while the trailer plays; often
    // enough that YouTube's full-screen button feels immediate.
    Timer {
        interval: 250
        repeat: true
        running: youtube.errorCode === 0 && youtube.videoId !== ""
        onTriggered: {
            view.runJavaScript("window.vortexError || 0", (code) => {
                if (Number(code)) youtube.errorCode = Number(code)
            })
            view.runJavaScript("document.fullscreenElement ? 1 : 0", (result) => {
                const on = Number(result) === 1
                if (on === youtube.pageFullscreen)
                    return
                youtube.pageFullscreen = on
                if (on !== youtube.fullscreen)
                    youtube.fullscreenRequested(on)
            })
        }
    }

    // YouTube's own error screen is easy to miss and offers nothing to do;
    // this one offers the browser.
    Rectangle {
        anchors.fill: parent
        visible: youtube.errorCode !== 0
        color: "black"

        Column {
            anchors.centerIn: parent
            spacing: 18

            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: youtube.errorCode === 101 || youtube.errorCode === 150
                      ? "This video can only be watched on YouTube."
                      : "This video couldn't be played here."
                color: Theme.textBody
                font.pixelSize: 15
            }

            Rectangle {
                id: openButton
                anchors.horizontalCenter: parent.horizontalCenter
                width: openLabel.implicitWidth + 36; height: 44; radius: 8
                color: openArea.containsMouse ? Theme.bgEmphasis : Theme.bgActive
                border.width: openArea.containsMouse ? 2 : 0
                border.color: Theme.focusRing
                Behavior on color { ColorAnimation { duration: 150 } }

                Text {
                    id: openLabel
                    anchors.centerIn: parent
                    text: "OPEN ON YOUTUBE"
                    color: Theme.textPrimary
                    font.pixelSize: 12; font.bold: true; font.letterSpacing: 1
                }
                MouseArea {
                    id: openArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: Qt.openUrlExternally(youtube.watchUrl)
                }
            }
        }
    }
}
