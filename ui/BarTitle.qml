import QtQuick
import Vortex

// What the top bar says you are on: a game's logo while its page is open, or
// its name when it has none; the page's own name otherwise. A logo still
// loading counts as having one, so the name does not flash in ahead of it; one
// that fails to load gives way to the name.
Item {
    id: title

    property string text: ""
    property string logoSource: ""
    // The most it may take of the bar.
    property real room: 420

    readonly property bool hasLogo: title.logoSource !== "" && logo.status !== Image.Error

    implicitWidth: title.hasLogo ? logo.paintedWidth : Math.min(words.implicitWidth, title.room)
    implicitHeight: 50
    Accessible.role: Accessible.Heading
    Accessible.name: title.text

    Image {
        id: logo
        width: Math.min(title.room, 420)
        height: parent.height
        source: title.logoSource
        // SteamGridDB logos are stored up to 8334x2051; decode only what the
        // bar draws.
        sourceSize.height: 100
        fillMode: Image.PreserveAspectFit
        horizontalAlignment: Image.AlignLeft
        asynchronous: true
        smooth: true; mipmap: true
        opacity: title.hasLogo && logo.status === Image.Ready ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
    }
    Text {
        id: words
        anchors.verticalCenter: parent.verticalCenter
        width: Math.min(implicitWidth, title.room)
        visible: !title.hasLogo
        text: title.text
        color: Theme.textPrimary
        font.pixelSize: 24; font.weight: Font.Black; font.letterSpacing: -0.6
        elide: Text.ElideRight
    }
}
