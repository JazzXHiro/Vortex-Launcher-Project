pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Effects
import Vortex

// The bar that slides in once the page's own title has scrolled away: a slice
// of the banner with the game's logo on it and, for a game that can be played,
// Play at its right. Under CLOSE and the lightboxes.
Item {
    id: dock

    property bool shown: false
    // All the way in, so whatever is behind it can go unseen.
    readonly property bool settled: dock.shown && dock.opacity === 1 && dock.y === 0
    readonly property int cornerRadius: 20
    // The banner, and the title's logo or name.
    property string source: ""
    property string logoSource: ""
    property string name: ""

    property bool canPlay: false
    property bool launching: false
    property bool running: false
    property bool quitting: false
    property bool mouseInControl: true
    signal played()
    // It sits outside the scrolling body, so the wheel is handed back to it.
    signal wheeled(var wheel)

    height: 84
    y: dock.shown ? 0 : -12
    opacity: dock.shown ? 1.0 : 0.0
    visible: opacity > 0
    Behavior on y { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
    Behavior on opacity { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }

    // The shade it throws on the page below.
    Rectangle {
        anchors { left: parent.left; right: parent.right; top: parent.bottom }
        height: 26
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#80000000" }
            GradientStop { position: 0.4; color: "#38000000" }
            GradientStop { position: 1.0; color: "#00000000" }
        }
    }

    // Rounded with the page at the top and square where it meets it.
    Rectangle {
        id: shape
        anchors.fill: parent
        topLeftRadius: dock.cornerRadius; topRightRadius: dock.cornerRadius
        visible: false
        layer.enabled: true
    }
    Item {
        anchors.fill: parent
        layer.enabled: true
        layer.effect: MultiEffect {
            maskEnabled: true
            maskSource: shape
            // Maps the mask's alpha straight through, so the corners keep
            // their antialiasing (see FrostedHero.qml).
            maskThresholdMin: 0.5
            maskSpreadAtMin: 1.0
        }

        Rectangle { anchors.fill: parent; color: ClassicTheme.bgPanel }

        // As wide as the bar and as tall as that makes it, slid up so the bar
        // cuts a little above the banner's middle, where faces and horizons are.
        Image {
            id: art
            width: parent.width
            height: Math.max(parent.height, art.implicitWidth > 0
                             ? width * art.implicitHeight / art.implicitWidth : 0)
            y: -(height - parent.height) * 0.42
            source: dock.source
            sourceSize.width: Math.max(960, Math.ceil(dock.width * Screen.devicePixelRatio))
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            opacity: art.status === Image.Ready ? 1.0 : 0.0
            Behavior on opacity { NumberAnimation { duration: 300; easing.type: Easing.OutCubic } }
        }

        // Dark under the title and under Play, clearing between them.
        Rectangle {
            anchors.fill: parent
            opacity: title.darkLogo ? 0.0 : 1.0
            Behavior on opacity { NumberAnimation { duration: 200 } }
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0.0;  color: Qt.alpha(ClassicTheme.bgPanel, 0.95) }
                GradientStop { position: 0.28; color: Qt.alpha(ClassicTheme.bgPanel, 0.88) }
                GradientStop { position: 0.54; color: Qt.alpha(ClassicTheme.bgPanel, 0.42) }
                GradientStop { position: 0.78; color: Qt.alpha(ClassicTheme.bgPanel, 0.74) }
                GradientStop { position: 1.0;  color: Qt.alpha(ClassicTheme.bgPanel, 0.92) }
            }
        }
        // Light under a logo drawn in dark ink.
        Rectangle {
            anchors.fill: parent
            opacity: title.darkLogo ? 1.0 : 0.0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: 200 } }
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0.0;  color: Qt.alpha(ClassicTheme.paper, 0.96) }
                GradientStop { position: 0.24; color: Qt.alpha(ClassicTheme.paper, 0.9) }
                GradientStop { position: 0.48; color: Qt.alpha(ClassicTheme.paper, 0.0) }
            }
            Rectangle {
                anchors.fill: parent
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0.46; color: Qt.alpha(ClassicTheme.bgPanel, 0.0) }
                    GradientStop { position: 0.78; color: Qt.alpha(ClassicTheme.bgPanel, 0.74) }
                    GradientStop { position: 1.0;  color: Qt.alpha(ClassicTheme.bgPanel, 0.92) }
                }
            }
        }

        // The panels' silver along its foot.
        Rectangle {
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: 1
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0.0; color: ClassicTheme.buttonLine }
                GradientStop { position: 0.5; color: ClassicTheme.silverHalo }
                GradientStop { position: 1.0; color: ClassicTheme.buttonLine }
            }
        }
    }

    // Keeps clicks off the content underneath.
    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        onWheel: (wheel) => dock.wheeled(wheel)
    }

    ClassicStickyTitle {
        id: title
        anchors { left: parent.left; leftMargin: 40; top: parent.top; bottom: parent.bottom
                  right: playButton.visible ? playButton.left : parent.right
                  rightMargin: playButton.visible ? 20 : 84 }
        name: dock.name
        logoSource: dock.logoSource
    }

    // Mouse only: the pad goes back up to the action row's own.
    ClassicPlayButton {
        id: playButton
        anchors { right: parent.right; rightMargin: 84; verticalCenter: parent.verticalCenter }
        visible: dock.canPlay
        height: 44
        labelSize: 17
        iconSize: 14
        launching: dock.launching
        running: dock.running
        quitting: dock.quitting
        mouseInControl: dock.mouseInControl
        onTriggered: dock.played()
    }
}
