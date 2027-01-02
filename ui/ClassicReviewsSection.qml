pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Shapes
import Vortex
import "DetailsFormat.js" as Format

// Reviews: Steam's summary and its ten most helpful reviews, or the critic
// and IGDB scores when the game is not on Steam or has no reviews there. The
// cards are ReviewsSection.qml's, two across while there is room.
Column {
    id: reviewsSection

    property var api: vortexApi
    property var details: ({})
    // The bridge's browseReviews map.
    property var reviews: ({})
    // Hover only lights a card while the mouse, not the pad, is in control.
    property bool mouseInControl: true
    // The review the controller is on, or -1; the page steps it with up and
    // down and A expands it.
    property int focusedIndex: -1

    readonly property bool reducedMotion: !!reviewsSection.api && reviewsSection.api.reduceMotion === true

    readonly property int count: reviewRepeater.count
    function cardAt(index) { return reviewRepeater.itemAt(index) }
    function toggle(index) {
        const card = reviewRepeater.itemAt(index)
        if (card) card.expanded = !card.expanded
    }

    // The pad steps down a column and across the row by this.
    readonly property int columns: reviewsSection.width >= 900 ? 2 : 1
    readonly property int gutter: 16

    spacing: 12

    Flow {
        width: reviewsSection.width
        spacing: 16
        ClassicDetailsSectionTitle { id: heading; text: "Reviews" }

        Text {
            width: Math.min(implicitWidth, reviewsSection.width)
            // On the heading's baseline while the two share a line.
            topPadding: Math.max(0, heading.baselineOffset - summaryFont.ascent)
            FontMetrics { id: summaryFont; font.pixelSize: 16 }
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
    }

    // Each card goes under the one before it in its own column, so a card that
    // opens only pushes its column down.
    Item {
        id: board
        width: reviewsSection.width
        visible: reviewsSection.count > 0
        // Bumped as cards come and go: itemAt() alone tells a binding nothing.
        property int revision: 0
        height: {
            board.revision
            let foot = 0
            for (let i = Math.max(0, reviewRepeater.count - reviewsSection.columns); i < reviewRepeater.count; ++i) {
                const card = reviewRepeater.itemAt(i)
                if (card) foot = Math.max(foot, card.y + card.height)
            }
            return foot
        }

        Repeater {
            id: reviewRepeater
            model: (reviewsSection.reviews && reviewsSection.reviews.reviews) || []
            onItemAdded: board.revision++
            onItemRemoved: board.revision++
            delegate: Rectangle {
                id: reviewCard
                required property var modelData
                required property int index
                property bool expanded: false

                readonly property bool padFocused:
                    reviewCard.index === reviewsSection.focusedIndex && !reviewsSection.mouseInControl
                readonly property bool hovered:
                    (cardHover.hovered && reviewsSection.mouseInControl) || reviewCard.padFocused
                onHoveredChanged: if (reviewCard.hovered && !reviewsSection.reducedMotion) sheenSweep.restart()
                // Green for a recommendation, red for a pan: the backlight, the
                // edge and the halo all take this one colour.
                readonly property color glow: modelData.votedUp ? ClassicTheme.reviewUp : ClassicTheme.reviewDown

                // Where it is on its way in; hover adds a small lift of its own.
                property real rise: reviewsSection.reducedMotion ? 0 : 16
                property real hoverLift: hovered && !reviewsSection.reducedMotion ? -3 : 0
                // Where the hover sheen's band sits, as a fraction of the width;
                // parked off the left edge between sweeps.
                property real sheen: -0.4

                Behavior on hoverLift { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }

                readonly property Item above: {
                    board.revision
                    return reviewCard.index >= reviewsSection.columns
                           ? reviewRepeater.itemAt(reviewCard.index - reviewsSection.columns) : null
                }
                width: (reviewsSection.width - (reviewsSection.columns - 1) * reviewsSection.gutter)
                       / reviewsSection.columns
                x: (reviewCard.index % reviewsSection.columns) * (reviewCard.width + reviewsSection.gutter)
                y: reviewCard.above ? reviewCard.above.y + reviewCard.above.height + reviewsSection.gutter : 0
                height: reviewColumn.implicitHeight + 40
                radius: 14
                color: Qt.tint(ClassicTheme.reviewCard, Qt.alpha(glow, 0.04))
                border.width: reviewCard.padFocused ? 3 : 1
                border.color: reviewCard.padFocused ? ClassicTheme.focusRing : Qt.alpha(glow, hovered ? 0.7 : 0.28)
                Behavior on border.color { ColorAnimation { duration: 220 } }

                opacity: 0
                // Translate, not y: y is the card's place, and the lift must not
                // shove the cards below it.
                transform: Translate { y: reviewCard.rise + reviewCard.hoverLift }

                // Steam's reviews land after IGDB's answer, so each card drifts up
                // into place as it arrives, a beat after the one above it, the way
                // the page's other sections do.
                SequentialAnimation {
                    running: true
                    PauseAnimation { duration: Math.min(reviewCard.index, 9) * 55 }
                    ParallelAnimation {
                        NumberAnimation {
                            target: reviewCard; property: "opacity"
                            to: 1.0; duration: 280; easing.type: Easing.OutCubic
                        }
                        NumberAnimation {
                            target: reviewCard; property: "rise"
                            to: 0; duration: 420; easing.type: Easing.OutCubic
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
                // blurred coloured shadow. Kept inside the 16px between cards
                // so it never reaches the next card.
                Item {
                    z: -1
                    anchors.fill: parent
                    opacity: reviewCard.hovered ? 0.9 : 0.3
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
                            GradientStop { position: 0.0;  color: Qt.alpha(reviewCard.glow, 0.34) }
                            GradientStop { position: 0.25; color: Qt.alpha(reviewCard.glow, 0.12) }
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
                            GradientStop { position: 0.0;  color: Qt.alpha(ClassicTheme.gloss, 0.09) }
                            GradientStop { position: 0.44; color: Qt.alpha(ClassicTheme.gloss, 0.035) }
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
                        GradientStop { position: 0.5; color: Qt.alpha(ClassicTheme.gloss, 0.28) }
                        GradientStop { position: 1.0; color: Qt.alpha(ClassicTheme.gloss, 0.0) }
                    }
                }

                Column {
                    id: reviewColumn
                    anchors { left: parent.left; right: parent.right; top: parent.top
                              leftMargin: 24; rightMargin: 24; topMargin: 20 }
                    spacing: 10

                    Flow {
                        width: parent.width
                        spacing: 12
                        Image {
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
                            height: 24
                            verticalAlignment: Text.AlignVCenter
                            text: reviewCard.modelData.votedUp ? "Recommended" : "Not recommended"
                            color: reviewCard.modelData.votedUp ? ClassicTheme.reviewUpText : ClassicTheme.reviewDownText
                            font.pixelSize: 16; font.weight: Font.Bold
                        }
                        Text {
                            width: Math.min(implicitWidth, parent.width)
                            height: 24
                            verticalAlignment: Text.AlignVCenter
                            elide: Text.ElideRight
                            text: reviewCard.modelData.hours + " hrs on record  ·  "
                                  + reviewCard.modelData.date
                                  + (reviewCard.modelData.votesUp > 0
                                     ? "  ·  " + reviewCard.modelData.votesUp + " found this helpful" : "")
                            color: ClassicTheme.textMuted
                            font.pixelSize: 14
                        }
                    }

                    Text {
                        id: reviewText
                        width: parent.width
                        text: Format.plainReview(reviewCard.modelData.text)
                        textFormat: Text.PlainText
                        color: ClassicTheme.textBody
                        font.pixelSize: 16
                        lineHeight: 1.4
                        wrapMode: Text.WordWrap
                        maximumLineCount: reviewCard.expanded ? 1000 : 6
                        elide: Text.ElideRight
                    }

                    ClassicTextLink {
                        visible: reviewText.truncated || reviewCard.expanded
                        text: reviewCard.expanded ? "Show less" : "Read more"
                        onClicked: reviewCard.expanded = !reviewCard.expanded
                    }
                }
            }
        }
    }
}
