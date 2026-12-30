import QtQuick
import Vortex

// About: IGDB's summary, with the storyline behind "Show more".
Column {
    id: about

    property var details: ({})
    property bool storyExpanded: false
    // The pad's stop, already gated on the pad being in control.
    property bool padFocused: false

    readonly property bool hasContent:
        !!about.details && (!!about.details.summary || !!about.details.storyline)

    // A on the section: the storyline, when there is one. True if it did
    // anything.
    function toggleStory() {
        if (!about.details || !about.details.storyline)
            return false
        about.storyExpanded = !about.storyExpanded
        return true
    }

    spacing: 14

    DetailsSectionTitle {
        text: "About"
        HoverFill { shown: about.padFocused; reachX: 8; reachY: 3 }
    }
    Text {
        width: Math.min(about.width, 860)
        text: (about.details && about.details.summary) || ""
        visible: text !== ""
        color: Theme.textBody
        font.pixelSize: 17
        lineHeight: 1.4
        wrapMode: Text.WordWrap
        textFormat: Text.PlainText
    }
    Text {
        width: Math.min(about.width, 860)
        visible: about.storyExpanded && text !== ""
        text: (about.details && about.details.storyline) || ""
        color: Theme.textBody
        font.pixelSize: 17
        lineHeight: 1.4
        wrapMode: Text.WordWrap
        textFormat: Text.PlainText
    }
    TextLink {
        visible: !!about.details && !!about.details.storyline
        text: about.storyExpanded ? "Show less" : "Show more"
        lit: about.padFocused
        onClicked: about.storyExpanded = !about.storyExpanded
    }
}
