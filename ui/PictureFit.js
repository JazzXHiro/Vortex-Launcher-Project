.pragma library

// Where a profile picture goes in its frame, shared by the page, the top bar's
// button and AdjustPicture.qml so that all three show the same crop.
//
// zoom 1 just covers the frame. cx and cy say which point of the picture, 0 to
// 1 across and down it, sits at the frame's middle. The point is held back far
// enough from the edges that the picture never leaves a gap, and the values
// actually used come back with the box.
function place(frameW, frameH, imageW, imageH, zoom, cx, cy) {
    if (!(frameW > 0 && frameH > 0 && imageW > 0 && imageH > 0))
        return { x: 0, y: 0, width: 0, height: 0, zoom: 1, cx: 0.5, cy: 0.5 }
    const z = Math.max(1, Math.min(3, zoom || 1))
    const scale = Math.max(frameW / imageW, frameH / imageH) * z
    const w = imageW * scale, h = imageH * scale
    // Half the frame, as a share of the picture: at most half of it.
    const halfW = Math.min(0.5, frameW / w / 2), halfH = Math.min(0.5, frameH / h / 2)
    const px = Math.max(halfW, Math.min(1 - halfW, cx))
    const py = Math.max(halfH, Math.min(1 - halfH, cy))
    return { x: frameW / 2 - px * w, y: frameH / 2 - py * h,
             width: w, height: h, zoom: z, cx: px, cy: py }
}
