import QtQuick
import "PictureFit.js" as PictureFit

// A profile picture in its frame: { url, zoom, cx, cy } as the bridge's
// profile gives it, placed by PictureFit.js. Nothing shows until it has loaded.
Item {
    id: frame

    property var picture: null
    // Off while the launcher is in the background, to let go of the image.
    property bool wanted: true
    // The most pixels to keep of the picture's longer side.
    property int detail: 0
    readonly property bool shown: image.status === Image.Ready

    readonly property var box: PictureFit.place(
        frame.width, frame.height, image.implicitWidth, image.implicitHeight,
        frame.picture ? frame.picture.zoom : 1,
        frame.picture ? frame.picture.cx : 0.5,
        frame.picture ? frame.picture.cy : 0.5)

    clip: true

    Image {
        id: image
        x: frame.box.x
        y: frame.box.y
        width: frame.box.width
        height: frame.box.height
        source: frame.wanted && frame.picture ? frame.picture.url : ""
        sourceSize: frame.detail > 0 ? Qt.size(frame.detail, frame.detail) : undefined
        fillMode: Image.Stretch
        asynchronous: true
        mipmap: true
        visible: status === Image.Ready
    }
}
