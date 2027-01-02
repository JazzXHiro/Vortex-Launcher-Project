import QtQuick
import Vortex

// ABOUT: IGDB's summary, with the storyline behind a toggle, on a silver panel.
// Beside a shorter panel a long summary is cut to that panel's height, with
// Read more for the rest.
GlossPanel {
    id: about

    property var details: ({})
    // Beside Your game the panel holds its place until IGDB answers, so
    // nothing jumps when it does.
    property bool waiting: false
    // How far in the words have faded, 0 to 1.
    property real reveal: 1.0
    // The height of the panel beside this one, or 0 to show every word.
    property real besideHeight: 0

    property bool expanded: false
    property bool storyExpanded: false
    // Read less was pressed: what was being read may have been far below.
    signal folded()

    readonly property string summary: (about.details && about.details.summary) || ""
    readonly property string storyline: (about.details && about.details.storyline) || ""
    readonly property bool hasContent: about.summary !== "" || about.storyline !== ""

    // ── The cut ─────────────────────────────────────────────────────────────
    readonly property int lineStep: 26
    readonly property int linksHeight: 46      // the row of links and the gap over it
    readonly property int fewestLines: 4
    readonly property real wholeHeight: (about.summary !== "" ? wholeSummary.lineCount * about.lineStep : 0)
                                        + (about.storyline !== "" ? about.linksHeight : 0)
    readonly property real roomHeight: Math.max(about.besideHeight - about.frameHeight,
                                                about.fewestLines * about.lineStep + about.linksHeight)
    // Not for the sake of one line.
    readonly property bool long: about.besideHeight > 0
                                 && about.wholeHeight > about.roomHeight + about.lineStep
    readonly property int shortLines: Math.floor((about.roomHeight - about.linksHeight) / about.lineStep)
    readonly property bool cut: about.long && !about.expanded
    // How tall the panel stands with nothing opened, so the one beside it can
    // stay that tall while this one grows.
    readonly property real restingHeight: about.frameHeight
        + (about.long ? about.shortLines * about.lineStep + about.linksHeight : about.wholeHeight)

    title: "ABOUT"

    // What A on the panel does next, for the hint bar; "" for nothing.
    readonly property string nextStep: about.cut ? "Read more"
                                     : about.storyline !== "" && !about.storyExpanded ? "Storyline"
                                     : about.long ? "Read less"
                                     : about.storyline !== "" ? "Hide storyline" : ""

    function fold() {
        about.expanded = false
        about.storyExpanded = false
    }

    function readLess() {
        about.fold()
        about.folded()
    }

    // A on the panel: the rest of the summary, then the storyline, then back
    // to the start. True if it did anything.
    function advance() {
        if (about.nextStep === "")
            return false
        if (about.cut)
            about.expanded = true
        else if (about.storyline !== "" && !about.storyExpanded)
            about.storyExpanded = true
        else
            about.readLess()
        return true
    }

    // Counts the lines of the whole summary; never drawn.
    Text {
        id: wholeSummary
        parent: about
        visible: false
        width: summaryText.width
        text: about.summary
        font: summaryText.font
        wrapMode: summaryText.wrapMode
        textFormat: summaryText.textFormat
    }

    Column {
        id: aboutColumn
        width: parent.width
        opacity: about.waiting ? 1.0 : about.reveal
        spacing: 14

        Text {
            visible: about.waiting && !about.hasContent
            text: "Loading the description…"
            color: ClassicTheme.onSilverLabel
            font.pixelSize: 17
        }

        // Kept to a comfortable line, however wide the panel.
        Text {
            id: summaryText
            width: Math.min(aboutColumn.width, 700)
            // Cut, it runs on through the paragraph breaks: they would spend
            // the few lines there are.
            text: about.cut ? about.summary.replace(/\s*\n\s*/g, " ") : about.summary
            visible: text !== ""
            maximumLineCount: about.cut ? about.shortLines : 100000
            elide: about.cut ? Text.ElideRight : Text.ElideNone
            color: ClassicTheme.onSilverText
            font.pixelSize: 17
            lineHeightMode: Text.FixedHeight; lineHeight: about.lineStep
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
        }

        Text {
            width: Math.min(aboutColumn.width, 700)
            visible: about.storyExpanded && !about.cut && text !== ""
            text: about.storyline
            color: ClassicTheme.onSilverText
            font.pixelSize: 16
            lineHeightMode: Text.FixedHeight; lineHeight: about.lineStep
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
        }

        Row {
            visible: about.long || about.storyline !== ""
            spacing: 32

            ClassicTextLink {
                visible: about.long
                text: about.cut ? "Read more" : "Read less"
                onClicked: {
                    if (about.cut)
                        about.expanded = true
                    else
                        about.readLess()
                }
            }
            ClassicTextLink {
                visible: about.storyline !== "" && !about.cut
                text: about.storyExpanded ? "Hide storyline" : "Read the storyline"
                onClicked: about.storyExpanded = !about.storyExpanded
            }
        }
    }
}
