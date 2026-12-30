import QtQuick
import Vortex

// The details pages' sticky title: the game's logo when it has one, else its
// name. A logo still loading counts as having one, so the name does not flash
// in ahead of it; one that fails to load gives way to the name.
Item {
    id: title

    property string name: ""
    // The hero's logo as it loads it (FrostedHero.shownLogo): empty while the
    // page is closed, so nothing is held then.
    property string logoSource: ""

    readonly property bool hasLogo: title.logoSource !== "" && logo.status !== Image.Error

    Image {
        id: logo
        anchors { left: parent.left; verticalCenter: parent.verticalCenter }
        width: Math.min(parent.width, 520)
        height: 70
        source: title.logoSource
        // SteamGridDB logos are stored up to 8334x2051; decode only what the
        // strip draws.
        sourceSize.height: 140
        fillMode: Image.PreserveAspectFit
        horizontalAlignment: Image.AlignLeft
        asynchronous: true
        cache: true
        smooth: true; mipmap: true
        opacity: title.hasLogo && logo.status === Image.Ready ? 1.0 : 0.0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: 300; easing.type: Easing.OutCubic } }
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
