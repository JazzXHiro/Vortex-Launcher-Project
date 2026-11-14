pragma ComponentBehavior: Bound
import QtQuick
import Vortex

// The screenshots and trailers of a details page, and which of them is open
// full size. Shared by BrowseDetails.qml and GameDetails.qml, which put
// ScreenshotStrip / TrailerStrip in the body and ScreenshotLightbox /
// TrailerLightbox over it, all reading this.
//
// An Item only so it can hold the arrow and Space shortcuts; it draws nothing.
Item {
    id: media

    property var api: vortexApi
    // The bridge's browseDetails map for the game on the page.
    property var details: ({})
    // The page is showing; the shortcuts are live only then.
    property bool active: false

    // Zero size rather than invisible, so nothing about the shortcuts' context
    // depends on this item being shown.
    width: 0; height: 0

    // Index into screenshots of the one shown full size, or -1.
    property int lightboxIndex: -1
    readonly property var screenshots: media.details && media.details.screenshots
                                       ? media.details.screenshots : []

    // Steam's own trailers when it has any, streamed by TrailerPlayer; IGDB's
    // YouTube videos otherwise, played by YouTubePlayer. The fallback waits
    // for Steam's answer, so it is never shown only to be swapped out.
    readonly property bool trailersLoading: !!media.api && media.api.browseTrailersLoading
    readonly property var trailers: {
        const steam = media.api && media.api.browseTrailers ? media.api.browseTrailers : []
        if (steam.length > 0)
            return steam.map(t => ({ name: t.name, thumb: t.thumb, url: t.url, youtubeId: "" }))
        if (media.trailersLoading)
            return []
        return ((media.details && media.details.youtubeVideos) || [])
            .map(v => ({ name: v.name, thumb: v.thumb, url: "", youtubeId: v.id }))
    }
    // Index into trailers of the one playing in the trailer lightbox, or -1.
    // The player exists only while this is set; see TrailerLightbox.qml.
    property int trailerIndex: -1
    readonly property var currentTrailer:
        media.trailerIndex >= 0 && media.trailerIndex < media.trailers.length
            ? media.trailers[media.trailerIndex] : null
    // A late answer can change the list under an open lightbox.
    onTrailersChanged: if (media.trailerIndex >= media.trailers.length) media.trailerIndex = -1

    // The trailer lightbox's live player, set by TrailerLightbox.
    property var player: null

    // The open trailer fills the screen: the page grows to the whole window
    // (GameDetails / BrowseDetails bind their size to this), the lightbox
    // drops its margins, and the window itself goes full screen. Stepping to
    // another trailer keeps it; closing the trailer ends it.
    property bool trailerFullscreen: false
    onTrailerIndexChanged: if (media.trailerIndex < 0) media.trailerFullscreen = false

    // What the window was before going full screen, put back after. A window
    // that was already full screen stays so.
    property int restoreVisibility: Window.Windowed
    onTrailerFullscreenChanged: {
        const win = media.Window.window
        if (!win)
            return
        if (media.trailerFullscreen) {
            media.restoreVisibility = win.visibility
            if (win.visibility !== Window.FullScreen)
                win.visibility = Window.FullScreen
        } else if (win.visibility === Window.FullScreen
                   && media.restoreVisibility !== Window.FullScreen) {
            win.visibility = media.restoreVisibility === Window.Maximized
                             ? Window.Maximized : Window.Windowed
        }
    }

    function toggleFullscreen() {
        if (media.trailerIndex >= 0)
            media.trailerFullscreen = !media.trailerFullscreen
    }

    readonly property bool anyOpen: media.lightboxIndex >= 0 || media.trailerIndex >= 0

    function openScreenshot(index) {
        media.trailerIndex = -1
        media.lightboxIndex = index
    }
    function openTrailer(index) {
        media.lightboxIndex = -1
        media.trailerIndex = index
    }
    function closeAll() {
        media.lightboxIndex = -1
        media.trailerIndex = -1
    }

    function stepTrailer(step) {
        const n = media.trailers.length
        if (n === 0) return
        media.trailerIndex = (media.trailerIndex + step + n) % n
    }
    function toggleTrailer() {
        if (media.player) media.player.togglePlay()
    }
    function stepLightbox(step) {
        const n = media.screenshots.length
        if (n === 0) return
        media.lightboxIndex = (media.lightboxIndex + step + n) % n
    }

    // The pad, while a lightbox is open: left/right step through it and
    // nothing else moves; on a trailer, up goes full screen and down comes
    // back. True means a lightbox took the input.
    function navigate(direction) {
        if (media.trailerIndex >= 0) {
            if (direction === "left") media.stepTrailer(-1)
            else if (direction === "right") media.stepTrailer(1)
            else if (direction === "up") media.trailerFullscreen = true
            else if (direction === "down") media.trailerFullscreen = false
            return true
        }
        if (media.lightboxIndex >= 0) {
            if (direction === "left") media.stepLightbox(-1)
            else if (direction === "right") media.stepLightbox(1)
            return true
        }
        return false
    }
    // A: pause or play a trailer, or the next screenshot.
    function activate() {
        if (media.trailerIndex >= 0) {
            media.toggleTrailer()
            return true
        }
        if (media.lightboxIndex >= 0) {
            media.stepLightbox(1)
            return true
        }
        return false
    }
    // Back: leave full screen, then close whichever lightbox is open.
    function handleBack() {
        if (media.trailerFullscreen) {
            media.trailerFullscreen = false
            return true
        }
        if (media.trailerIndex >= 0) {
            media.trailerIndex = -1
            return true
        }
        if (media.lightboxIndex >= 0) {
            media.lightboxIndex = -1
            return true
        }
        return false
    }

    Shortcut {
        sequence: "Left"
        enabled: media.active && media.lightboxIndex >= 0
        onActivated: media.stepLightbox(-1)
    }
    Shortcut {
        sequence: "Right"
        enabled: media.active && media.lightboxIndex >= 0
        onActivated: media.stepLightbox(1)
    }
    Shortcut {
        sequence: "Left"
        enabled: media.active && media.trailerIndex >= 0
        onActivated: media.stepTrailer(-1)
    }
    Shortcut {
        sequence: "Right"
        enabled: media.active && media.trailerIndex >= 0
        onActivated: media.stepTrailer(1)
    }
    Shortcut {
        sequence: "Space"
        enabled: media.active && media.trailerIndex >= 0
        onActivated: media.toggleTrailer()
    }
    Shortcut {
        sequence: "F"
        enabled: media.active && media.trailerIndex >= 0
        onActivated: media.toggleFullscreen()
    }
    Shortcut {
        sequence: "F11"
        enabled: media.active && media.trailerIndex >= 0
        onActivated: media.toggleFullscreen()
    }
}
