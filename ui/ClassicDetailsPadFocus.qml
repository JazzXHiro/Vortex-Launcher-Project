pragma ComponentBehavior: Bound
import QtQuick

// The controller's walk down a details page. Shared by GameDetails.qml and
// BrowseDetails.qml, which own the sections and bind their highlight to
// `zone` and the three indices here.
//
// The page is a stack of zones, top to bottom: the action row, ABOUT,
// DETAILS, TRAILERS, SCREENSHOTS and REVIEWS. Up and down move between zones
// (and, inside REVIEWS, from one review to the next); left and right move
// along the trailer and screenshot rows. The action row itself stays the
// page's own business: navigate() and accept() return false there, and the
// page carries on with its existing handling.
//
// An Item only so it can hold the scroll animation and timers; it draws
// nothing.
Item {
    id: padFocus

    width: 0; height: 0

    // The page's scrolling body, and the WheelScroller on it so a scroll the
    // pad starts can stop one the wheel left running.
    property Flickable view: null
    property var wheel: null
    // How much of the top of the body the sticky title covers once it docks,
    // plus a little air.
    property real topInset: 100
    // The page's DetailsMedia, which opens the lightboxes.
    property var media: null

    property Item about: null
    property Item facts: null
    property Item trailers: null
    property Item screenshots: null
    property Item reviews: null

    // ClassicGameDetails folds everything below ABOUT away under SHOW MORE. Down
    // with nothing left to step to asks for it to be unfolded, then carries on.
    property bool sectionsShown: true
    signal expandRequested()

    // Which part of the page the pad is on, and where inside it.
    property string zone: "actions"
    property int trailerIndex: 0
    property int shotIndex: 0
    property int reviewIndex: 0

    readonly property var order: ["actions", "about", "facts", "trailers", "screenshots", "reviews"]

    function reset() {
        scrollAnim.stop()
        expandWait.stop()
        settle.stop()
        padFocus.zone = "actions"
        padFocus.trailerIndex = 0
        padFocus.shotIndex = 0
        padFocus.reviewIndex = 0
    }

    // Folded away under the pad: back to the row it can still see.
    onSectionsShownChanged: {
        if (!padFocus.sectionsShown && padFocus.zone !== "about")
            padFocus.zone = "actions"
    }

    function itemFor(z) {
        switch (z) {
        case "about":       return padFocus.about
        case "facts":       return padFocus.facts
        case "trailers":    return padFocus.trailers
        case "screenshots": return padFocus.screenshots
        case "reviews":     return padFocus.reviews
        }
        return null
    }

    // A zone is a stop only while it is on screen and has something in it:
    // REVIEWS with only its summary line has nothing for A to open.
    function available(z) {
        if (z === "actions")
            return true
        const item = padFocus.itemFor(z)
        if (!item || !item.visible)
            return false
        if (z === "trailers" || z === "screenshots" || z === "reviews")
            return item.count > 0
        return true
    }

    function nextZone(from, step) {
        for (let i = from + step; i >= 0 && i < padFocus.order.length; i += step) {
            const z = padFocus.order[i]
            if (z !== "actions" && padFocus.available(z))
                return z
        }
        return ""
    }

    // ── Scrolling ───────────────────────────────────────────────────────────
    NumberAnimation {
        id: scrollAnim
        target: padFocus.view
        property: "contentY"
        duration: 260
        easing.type: Easing.OutCubic
    }

    function limit() {
        return padFocus.view ? Math.max(0, padFocus.view.contentHeight - padFocus.view.height) : 0
    }

    // Where the body is headed, not where it is mid-animation, so a quick
    // run of presses measures against the scroll it already asked for.
    function viewY() {
        return scrollAnim.running ? scrollAnim.to : padFocus.view.contentY
    }

    function scrollTo(y) {
        if (!padFocus.view)
            return
        if (padFocus.wheel)
            padFocus.wheel.stop()
        scrollAnim.stop()
        scrollAnim.to = Math.max(0, Math.min(padFocus.limit(), y))
        scrollAnim.start()
    }

    // Brings an item into view below the sticky title: only as far as it
    // takes, unless it is taller than the view, which then starts at its top.
    function reveal(item) {
        if (!padFocus.view || !item)
            return
        const top = item.mapToItem(padFocus.view.contentItem, 0, 0).y
        const bottom = top + item.height
        const viewTop = padFocus.viewY() + padFocus.topInset
        const viewBottom = padFocus.viewY() + padFocus.view.height - 24
        if (item.height > viewBottom - viewTop || top < viewTop)
            padFocus.scrollTo(top - padFocus.topInset)
        else if (bottom > viewBottom)
            padFocus.scrollTo(bottom - padFocus.view.height + 24)
    }

    function revealCurrent() {
        if (padFocus.zone === "actions")
            return
        if (padFocus.zone === "reviews" && padFocus.reviewIndex > 0)
            padFocus.reveal(padFocus.reviews.cardAt(padFocus.reviewIndex))
        else
            padFocus.reveal(padFocus.itemFor(padFocus.zone))
    }

    // Layout still moving (SHOW MORE sliding open, a review growing): check
    // the selection is still in view once it has finished.
    Timer {
        id: settle
        interval: 480
        onTriggered: padFocus.revealCurrent()
    }

    // Right stick: scroll the page freely, whatever is selected.
    function scrollStep(direction) {
        if (!padFocus.view || (direction !== "up" && direction !== "down"))
            return
        if (padFocus.wheel)
            padFocus.wheel.stop()
        scrollAnim.stop()
        const delta = direction === "down" ? 70 : -70
        padFocus.view.contentY = Math.max(0, Math.min(padFocus.limit(), padFocus.view.contentY + delta))
    }

    // ── Moving ──────────────────────────────────────────────────────────────
    function clampIndex(i, count) {
        return Math.max(0, Math.min(count - 1, i))
    }

    function enter(z) {
        padFocus.zone = z
        if (z === "actions") {
            padFocus.scrollTo(0)
            return
        }
        if (z === "trailers")
            padFocus.trailerIndex = padFocus.clampIndex(padFocus.trailerIndex, padFocus.trailers.count)
        else if (z === "screenshots")
            padFocus.shotIndex = padFocus.clampIndex(padFocus.shotIndex, padFocus.screenshots.count)
        else if (z === "reviews")
            padFocus.reviewIndex = padFocus.clampIndex(padFocus.reviewIndex, padFocus.reviews.count)
        padFocus.revealCurrent()
    }

    // Waits out the first frames of SHOW MORE opening, so the sections are
    // visible (and so count as stops) before the pad steps into them.
    Timer {
        id: expandWait
        interval: 60
        onTriggered: {
            const next = padFocus.nextZone(padFocus.order.indexOf(padFocus.zone), 1)
            if (next === "")
                return
            padFocus.enter(next)
            settle.restart()
        }
    }

    // True when the pad's press was used here; false leaves it to the page.
    function navigate(direction) {
        if (!padFocus.available(padFocus.zone))
            padFocus.zone = "actions"
        const vertical = direction === "up" || direction === "down"
        const step = (direction === "down" || direction === "right") ? 1 : -1

        if (padFocus.zone === "actions") {
            if (direction !== "down")
                return false
            const below = padFocus.nextZone(0, 1)
            if (below !== "") {
                padFocus.enter(below)
                return true
            }
            if (!padFocus.sectionsShown) {
                padFocus.expandRequested()
                expandWait.restart()
                return true
            }
            return false
        }

        if (vertical && padFocus.zone === "reviews") {
            // Down a column; off a full row onto a short last one, to its end.
            const across = padFocus.reviews.columns
            const last = padFocus.reviews.count - 1
            let next = padFocus.reviewIndex + step * across
            if (next > last && Math.floor(last / across) > Math.floor(padFocus.reviewIndex / across))
                next = last
            if (next >= 0 && next <= last) {
                padFocus.reviewIndex = next
                padFocus.revealCurrent()
                return true
            }
            if (step > 0) {
                // Past the last review: the rest of the page is just the end.
                padFocus.scrollTo(padFocus.limit())
                return true
            }
        }

        if (vertical) {
            const next = padFocus.nextZone(padFocus.order.indexOf(padFocus.zone), step)
            if (next !== "")
                padFocus.enter(next)
            else if (step > 0 && !padFocus.sectionsShown) {
                padFocus.expandRequested()
                expandWait.restart()
            }
            else if (step < 0)
                padFocus.enter("actions")
            return true
        }

        if (padFocus.zone === "trailers") {
            padFocus.trailerIndex = padFocus.clampIndex(padFocus.trailerIndex + step, padFocus.trailers.count)
        } else if (padFocus.zone === "screenshots") {
            padFocus.shotIndex = padFocus.clampIndex(padFocus.shotIndex + step, padFocus.screenshots.count)
        } else if (padFocus.zone === "reviews") {
            // Only along its own row.
            const across = padFocus.reviews.columns
            const next = padFocus.reviewIndex + step
            if (next >= 0 && next < padFocus.reviews.count
                && Math.floor(next / across) === Math.floor(padFocus.reviewIndex / across)) {
                padFocus.reviewIndex = next
                padFocus.revealCurrent()
            }
        }
        // ABOUT and DETAILS have nothing sideways to move to.
        return true
    }

    // A. True when it was used here.
    function accept() {
        if (!padFocus.available(padFocus.zone))
            padFocus.zone = "actions"
        switch (padFocus.zone) {
        case "about":
            if (padFocus.about.advance())
                settle.restart()
            return true
        case "facts":
            return true
        case "trailers":
            if (padFocus.media) padFocus.media.openTrailer(padFocus.trailerIndex)
            return true
        case "screenshots":
            if (padFocus.media) padFocus.media.openScreenshot(padFocus.shotIndex)
            return true
        case "reviews":
            padFocus.reviews.toggle(padFocus.reviewIndex)
            settle.restart()
            return true
        }
        return false
    }

    // A lightbox stepped with the pad (or opened with the mouse) leaves the
    // row's selection on the picture it was closed on.
    Connections {
        target: padFocus.media
        ignoreUnknownSignals: true
        function onLightboxIndexChanged() {
            if (padFocus.media.lightboxIndex >= 0)
                padFocus.shotIndex = padFocus.media.lightboxIndex
        }
        function onTrailerIndexChanged() {
            if (padFocus.media.trailerIndex >= 0)
                padFocus.trailerIndex = padFocus.media.trailerIndex
        }
    }
}
