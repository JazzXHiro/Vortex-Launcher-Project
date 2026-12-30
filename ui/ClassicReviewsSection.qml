pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Shapes
import Vortex
import "DetailsFormat.js" as Format

// REVIEWS: Steam's summary and its ten most helpful reviews, or the critic
// and IGDB scores when the game is not on Steam or has no reviews there.
Column {
    id: reviewsSection

    property var api: vortexApi
    property var details: ({})
    // The bridge's browseReviews map.
    property var reviews: ({})
    property int maxCardWidth: 1100
    // Hover only lights a card while the mouse, not the pad, is in control.
    property bool mouseInControl: true
    // The review the controller is on, or -1; the page steps it with up and
    // down and A expands it.
    property int focusedIndex: -1

    readonly property int count: reviewRepeater.count
    function cardAt(index) { return reviewRepeater.itemAt(index) }
    function toggle(index) {
        const card = reviewRepeater.itemAt(index)
        if (card) card.expanded = !card.expanded
    }

    spacing: 14

    ClassicDetailsSectionTitle { text: "REVIEWS" }

    Text {
        width: reviewsSection.width
        wrapMode: Text.WordWrap
        font.pixelSize: 16
        color: ClassicTheme.textBody
        text: {
            const d = reviewsSection.details || ({})
            const r = reviewsSection.reviews || ({})
            if (reviewsSection.api && reviewsSection.api.browseReviewsLoading)
                return "Loading Steam reviews…"
            if (d.steamAppId > 0 && r.error)
                return r.error
            if (d.steamAppId > 0 && r.total > 0) {
                const pct = Math.round(100 * r.positive / Math.max(1, r.positive + r.negative))
                return (r.summary ? r.summary + "  ·  " : "")
                       + pct + "% positive of " + Number(r.total).toLocaleString(Qt.locale(), "f", 0)
                       + " Steam reviews"
            }
            // No Steam app, or one nobody has reviewed.
            const scores = [
                Format.criticLine(d),
                Format.scoreLine(d.userScore, d.userCount, "ratings")
            ]
            const parts = []
            if (scores[0]) parts.push("Critics " + scores[0])
            if (scores[1]) parts.push("IGDB users " + scores[1])
            const lead = d.steamAppId > 0 ? "No Steam reviews yet." : "Not on Steam, so no player reviews."
            return parts.length ? lead + "  " + parts.join("  ·  ") : lead
        }
    }

    Repeater {
        id: reviewRepeater
        model: (reviewsSection.reviews && reviewsSection.reviews.reviews) || []
        delegate: Rectangle {
            id: reviewCard
            required property var modelData
            required property int index
            property bool expanded: false

            readonly property bool padFocused:
                reviewCard.index === reviewsSection.focusedIndex && !reviewsSection.mouseInControl
            readonly property bool hovered:
                (cardHover.hovered && reviewsSection.mouseInControl) || reviewCard.padFocused
            onHoveredChanged: if (reviewCard.hovered) sheenSweep.restart()
            // Green for a recommendation, red for a pan: the backlight, the
            // edge and the halo all take this one colour.
            readonly property color glow: modelData.votedUp ? ClassicTheme.reviewUp : ClassicTheme.reviewDown

            // Pop-in state, driven by popIn below; hover adds its own lift.
            property real rise: 22
            property real popScale: 0.94
            property real hoverLift: hovered ? -4 : 0
            property real hoverScale: hovered ? 1.012 : 1.0
            // Where the hover sheen's band sits, as a fraction of the width;
            // parked off the left edge between sweeps.
            property real sheen: -0.4

            Behavior on hoverLift { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
            Behavior on hoverScale { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }

            width: Math.min(reviewsSection.width, reviewsSection.maxCardWidth)
            height: reviewColumn.implicitHeight + 32
            radius: 12
            color: Qt.tint(ClassicTheme.bgSurface, Qt.alpha(glow, 0.05))
            border.width: reviewCard.padFocused ? 3 : 1
            border.color: reviewCard.padFocused ? ClassicTheme.focusRing : Qt.alpha(glow, hovered ? 0.75 : 0.4)
            Behavior on border.color { ColorAnimation { duration: 220 } }

            opacity: 0
            scale: popScale * hoverScale
            // Translate, not y: the Column owns y, and the lift must not
            // shove the cards below it.
            transform: Translate { y: reviewCard.rise + reviewCard.hoverLift }

            // Steam's reviews land after IGDB's answer, so each card pops up
            // on its own as it arrives, a beat after the one above it.
            SequentialAnimation {
                running: true
                PauseAnimation { duration: Math.min(reviewCard.index, 9) * 55 }
                ParallelAnimation {
                    NumberAnimation {
                        target: reviewCard; property: "opacity"
                        to: 1.0; duration: 320; easing.type: Easing.OutCubic
                    }
                    NumberAnimation {
                        target: reviewCard; property: "rise"
                        to: 0; duration: 480; easing.type: Easing.OutBack; easing.overshoot: 1.6
                    }
                    NumberAnimation {
                        target: reviewCard; property: "popScale"
                        to: 1.0; duration: 480; easing.type: Easing.OutBack; easing.overshoot: 2.2
                    }
                }
            }

            HoverHandler {
                id: cardHover
            }

            NumberAnimation {
                id: sheenSweep
                target: reviewCard; property: "sheen"
                from: -0.4; to: 1.4; duration: 900; easing.type: Easing.InOutQuad
            }

            // Halo: three stepped rings under the card, a cheap stand-in for a
            // blurred coloured shadow. Kept inside the Column's 14px spacing
            // so it never reaches the next card.
            Item {
                z: -1
                anchors.fill: parent
                opacity: reviewCard.hovered ? 1.0 : 0.45
                Behavior on opacity { NumberAnimation { duration: 220 } }
                Repeater {
                    model: [ { m: 3, a: 0.16 }, { m: 6, a: 0.08 }, { m: 10, a: 0.04 } ]
                    delegate: Rectangle {
                        required property var modelData
                        anchors.fill: parent
                        anchors.margins: -modelData.m
                        radius: reviewCard.radius + modelData.m
                        color: Qt.alpha(reviewCard.glow, modelData.a)
                    }
                }
            }

            // Inset by the border so the card's edge stays crisp, and rounded
            // to the card's own radius so nothing spills past the corners.
            // Declared before the text column, so it all paints under it.
            Shape {
                anchors.fill: parent
                anchors.margins: 1
                preferredRendererType: Shape.CurveRenderer

                // Backlight from the bottom-right corner.
                ShapePath {
                    strokeWidth: -1
                    fillGradient: RadialGradient {
                        centerX: reviewCard.width; centerY: reviewCard.height
                        focalX: centerX; focalY: centerY
                        // Kept small and fast-fading so the dark surface
                        // covers most of the card; the glow stays in the corner.
                        centerRadius: Math.min(reviewCard.width * 0.36, 400)
                        GradientStop { position: 0.0;  color: Qt.alpha(reviewCard.glow, 0.5) }
                        GradientStop { position: 0.25; color: Qt.alpha(reviewCard.glow, 0.16) }
                        GradientStop { position: 0.6;  color: Qt.alpha(reviewCard.glow, 0.04) }
                        GradientStop { position: 1.0;  color: Qt.alpha(reviewCard.glow, 0.0) }
                    }
                    PathRectangle {
                        x: 0; y: 0
                        width: reviewCard.width - 2; height: reviewCard.height - 2
                        radius: reviewCard.radius - 1
                    }
                }

                // Glossy reflection: a bright wash over the top that breaks
                // off at a soft horizon, the way light sits on curved glass.
                // Capped in height so tall, expanded cards keep it at the top.
                ShapePath {
                    strokeWidth: -1
                    fillGradient: LinearGradient {
                        x1: 0; y1: 0
                        x2: reviewCard.width * 0.12; y2: Math.min(reviewCard.height, 160)
                        GradientStop { position: 0.0;  color: Qt.alpha(ClassicTheme.gloss, 0.15) }
                        GradientStop { position: 0.44; color: Qt.alpha(ClassicTheme.gloss, 0.055) }
                        GradientStop { position: 0.5;  color: Qt.alpha(ClassicTheme.gloss, 0.015) }
                        GradientStop { position: 1.0;  color: Qt.alpha(ClassicTheme.gloss, 0.0) }
                    }
                    PathRectangle {
                        x: 0; y: 0
                        width: reviewCard.width - 2; height: reviewCard.height - 2
                        radius: reviewCard.radius - 1
                    }
                }

                // Hover sheen: a diagonal band of light that sweeps across
                // once each time the pointer arrives.
                ShapePath {
                    strokeWidth: -1
                    fillGradient: LinearGradient {
                        x1: reviewCard.sheen * reviewCard.width - 110; y1: 0
                        x2: reviewCard.sheen * reviewCard.width + 110; y2: 140
                        GradientStop { position: 0.0; color: Qt.alpha(ClassicTheme.gloss, 0.0) }
                        GradientStop { position: 0.5; color: Qt.alpha(ClassicTheme.gloss, 0.11) }
                        GradientStop { position: 1.0; color: Qt.alpha(ClassicTheme.gloss, 0.0) }
                    }
                    PathRectangle {
                        x: 0; y: 0
                        width: reviewCard.width - 2; height: reviewCard.height - 2
                        radius: reviewCard.radius - 1
                    }
                }
            }

            // Rim light along the top edge, fading out before the corners.
            Rectangle {
                x: reviewCard.radius; y: 1
                width: reviewCard.width - 2 * reviewCard.radius; height: 1
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0.0; color: Qt.alpha(ClassicTheme.gloss, 0.0) }
                    GradientStop { position: 0.5; color: Qt.alpha(ClassicTheme.gloss, 0.38) }
                    GradientStop { position: 1.0; color: Qt.alpha(ClassicTheme.gloss, 0.0) }
                }
            }

            Column {
                id: reviewColumn
                anchors { left: parent.left; right: parent.right; top: parent.top; margins: 16 }
                spacing: 10

                Row {
                    spacing: 12
                    Image {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 24; height: 24
                        source: reviewCard.modelData.votedUp
                                ? "assets/thumb_up.png" : "assets/thumb_down.png"
                        // The assets are 512x512; decode at twice the drawn
                        // size so it stays sharp on a scaled display without
                        // the GPU minifying the full bitmap.
                        sourceSize.width: 48
                        sourceSize.height: 48
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: reviewCard.modelData.votedUp ? "Recommended" : "Not recommended"
                        color: reviewCard.modelData.votedUp ? ClassicTheme.reviewUpText : ClassicTheme.reviewDownText
                        font.pixelSize: 14; font.bold: true
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: reviewCard.modelData.hours + " hrs on record  ·  "
                              + reviewCard.modelData.date
                              + (reviewCard.modelData.votesUp > 0
                                 ? "  ·  " + reviewCard.modelData.votesUp + " found this helpful" : "")
                        color: ClassicTheme.textFaint
                        font.pixelSize: 12
                    }
                }

                Text {
                    id: reviewText
                    width: parent.width
                    text: Format.plainReview(reviewCard.modelData.text)
                    textFormat: Text.PlainText
                    color: ClassicTheme.textBody
                    font.pixelSize: 14
                    lineHeight: 1.3
                    wrapMode: Text.WordWrap
                    maximumLineCount: reviewCard.expanded ? 1000 : 6
                    elide: Text.ElideRight
                }

                Text {
                    visible: reviewText.truncated || reviewCard.expanded
                    text: reviewCard.expanded ? "Show less" : "Read more"
                    color: moreArea.containsMouse ? ClassicTheme.linkHover : ClassicTheme.link
                    font.pixelSize: 13; font.bold: true
                    MouseArea {
                        id: moreArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: reviewCard.expanded = !reviewCard.expanded
                    }
                }
            }
        }
    }
}
