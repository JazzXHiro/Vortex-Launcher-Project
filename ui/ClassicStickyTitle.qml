import QtQuick
import Vortex

// The scrolled bar's title: the game's logo when it has one, else its name. A
// logo still loading counts as having one, so the name does not flash in ahead
// of it; one that fails to load gives way to the name.
Item {
    id: title

    property string name: ""
    // The hero's logo as it loads it (FrostedHero.shownLogo): empty while the
    // page is closed, so nothing is held then.
    property string logoSource: ""

    readonly property bool hasLogo: title.logoSource !== "" && logo.status !== Image.Error
    // A logo drawn in dark ink, which a dark bar would swallow.
    readonly property bool darkLogo: title.hasLogo && ink.dark

    Accessible.role: Accessible.Heading
    Accessible.name: title.name

    Image {
        id: logo
        anchors { left: parent.left; verticalCenter: parent.verticalCenter }
        width: Math.min(parent.width, 380)
        height: 54
        source: title.logoSource
        // SteamGridDB logos are stored up to 8334x2051; decode only what the
        // strip draws.
        sourceSize.height: 108
        fillMode: Image.PreserveAspectFit
        horizontalAlignment: Image.AlignLeft
        asynchronous: true
        cache: true
        smooth: true; mipmap: true
        opacity: title.hasLogo && logo.status === Image.Ready ? 1.0 : 0.0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: 300; easing.type: Easing.OutCubic } }
        // Both: a logo already cached goes in without the status ever changing.
        onStatusChanged: Qt.callLater(ink.look)
        onSourceChanged: Qt.callLater(ink.look)
    }

    // Reads off a thumbnail how much of the logo stands out from the bar's
    // dark (3:1, what large lettering needs). Drawn once per logo, never shown.
    Canvas {
        id: ink
        property bool dark: false
        width: 64; height: 24
        opacity: 0
        renderTarget: Canvas.Image
        renderStrategy: Canvas.Immediate

        // The canvas fetches its own copy of the logo, at the size the strip
        // decoded, and can draw nothing until that has come in.
        function look() {
            if (!ink.available || logo.status === Image.Loading)
                return
            if (logo.status !== Image.Ready)
                ink.dark = false
            else {
                if (!ink.isImageLoaded(logo.source))
                    ink.loadImage(logo.source, logo.sourceSize)
                // Not an else: one already cached is in at once, and says nothing.
                if (ink.isImageLoaded(logo.source))
                    ink.requestPaint()
            }
        }
        onAvailableChanged: ink.look()
        onImageLoaded: ink.look()

        onPaint: {
            if (logo.status !== Image.Ready || !ink.isImageLoaded(logo.source))
                return
            const ctx = ink.getContext("2d")
            ctx.clearRect(0, 0, ink.width, ink.height)
            ctx.drawImage(logo, 0, 0, ink.width, ink.height)
            const px = ctx.getImageData(0, 0, ink.width, ink.height).data
            const linear = c => c <= 10.3 ? c / 3294.6 : Math.pow((c / 255 + 0.055) / 1.055, 2.4)
            const base = 0.05 + 0.2126 * linear(ClassicTheme.bgPanel.r * 255)
                       + 0.7152 * linear(ClassicTheme.bgPanel.g * 255)
                       + 0.0722 * linear(ClassicTheme.bgPanel.b * 255)
            let inked = 0, readable = 0
            for (let i = 0; i < px.length; i += 4) {
                if (px[i + 3] < 50)
                    continue
                const l = 0.2126 * linear(px[i]) + 0.7152 * linear(px[i + 1]) + 0.0722 * linear(px[i + 2])
                ++inked
                if ((l + 0.05) / base >= 3)
                    ++readable
            }
            ink.dark = inked > 0 && readable / inked < 0.3
        }
    }

    Text {
        anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter }
        visible: !title.hasLogo
        text: title.name
        color: ClassicTheme.textPrimary
        font.pixelSize: 24; font.bold: true
        elide: Text.ElideRight
    }
}
