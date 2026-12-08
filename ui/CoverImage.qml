import QtQuick

// A card's cover art, for every card grid: Library, Favorites, Played,
// Recommendations, Wishlist and Browse.
//
// A cover's first appearance fades in. That is the one time its art actually
// arrives -- decoded from the full image or downloaded, then thumbnailed --
// and the fade is what makes that read as arrival rather than a pop. Every
// later load, scrolled back to, recycled onto another card, or brought back
// after a tab switch or the background trim, reads the thumbnail and shows at
// once: a fade there only made scrolling look slow. Which is which comes from
// the thumbnail provider (CoverThumbProvider::takeFresh), so local and
// network art behave alike.
//
// Until the art is ready the cover is transparent, so the card's own fill
// shows rather than the previous game's art on a recycled card. Opacity is
// driven from here; a user of this type sets no opacity of its own.
Image {
    id: cover

    asynchronous: true
    opacity: 0

    readonly property bool reduceMotion:
        typeof vortexApi !== "undefined" && vortexApi ? vortexApi.reduceMotion : false

    NumberAnimation {
        id: fade
        target: cover
        property: "opacity"
        from: 0
        to: 1
        duration: 250
        easing.type: Easing.OutCubic
    }

    function settle() {
        fade.stop()
        if (cover.status !== Image.Ready) {
            cover.opacity = 0
            return
        }
        const fresh = typeof coverThumbs !== "undefined" && coverThumbs
                      && coverThumbs.takeFresh(String(cover.source))
        if (fresh && !cover.reduceMotion)
            fade.start()
        else
            cover.opacity = 1
    }

    onStatusChanged: cover.settle()
    // A cover already in Qt's pixmap cache can be Ready before any change is
    // seen.
    Component.onCompleted: cover.settle()
}
