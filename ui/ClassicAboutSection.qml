import QtQuick
import Vortex

// ABOUT: IGDB's summary, with the storyline behind a toggle, on a silver panel.
GlossPanel {
    id: about

    property var details: ({})
    property bool storyExpanded: false

    readonly property bool hasContent:
        !!about.details && (!!about.details.summary || !!about.details.storyline)

    title: "ABOUT"

    // A on the panel: the storyline toggle, when there is one. True if it
    // did anything.
    function toggleStory() {
        if (!about.details || !about.details.storyline)
            return false
        about.storyExpanded = !about.storyExpanded
        return true
    }

    Column {
        id: aboutColumn
        width: parent.width
        spacing: 14

        Text {
            width: Math.min(aboutColumn.width, 1100)
            text: (about.details && about.details.summary) || ""
            visible: text !== ""
            color: ClassicTheme.textBody
            font.pixelSize: 16
            lineHeight: 1.35
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
        }

        Text {
            width: Math.min(aboutColumn.width, 1100)
            visible: about.storyExpanded && text !== ""
            text: (about.details && about.details.storyline) || ""
            // textSecondary greys out against the metal; body colour reads.
            color: ClassicTheme.textBody
            font.pixelSize: 15
            lineHeight: 1.35
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
        }

        Text {
            visible: !!about.details && !!about.details.storyline
            text: about.storyExpanded ? "Hide storyline" : "Read the storyline"
            color: storyToggleArea.containsMouse ? ClassicTheme.onSilverLinkHover : ClassicTheme.onSilverLink
            font.pixelSize: 14; font.bold: true
            MouseArea {
                id: storyToggleArea
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: about.storyExpanded = !about.storyExpanded
            }
        }
    }
}
