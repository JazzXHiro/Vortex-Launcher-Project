pragma ComponentBehavior: Bound
import QtQuick
import Vortex

// Trailers or screenshots, a few across. Clicking one emits picked(index); the
// page opens its lightbox on it through DetailsMedia. A long list shows its
// first rows until asked for the rest.
Column {
    id: media

    property string title
    property var items: []             // { thumb, name }
    property int columns: 4
    property int rows: 2
    // A play badge on each, and its name.
    property bool video: false
    // The size the thumbnails come at, so none is decoded past it.
    property size original: Qt.size(0, 0)
    // Hover only lights a card while the mouse, not the pad, is in control.
    property bool mouseInControl: true
    // The card the controller is on, or -1; the page owns the index and steps
    // it with left and right.
    property int focusedIndex: -1
    readonly property int count: media.items.length

    property bool expanded: false
    onItemsChanged: media.expanded = false
    onFocusedIndexChanged: if (media.focusedIndex >= media.fold) media.expanded = true
    readonly property int fold: media.columns * media.rows

    signal picked(int index)

    spacing: 16

    DetailsSectionTitle { text: media.title }

    Grid {
        id: grid
        width: media.width
        columns: media.columns
        spacing: 16
        readonly property real cardWidth:
            Math.floor((grid.width - (media.columns - 1) * grid.spacing) / media.columns)

        Repeater {
            model: media.expanded ? media.items : media.items.slice(0, media.fold)
            Rectangle {
                id: card
                required property var modelData
                required property int index
                readonly property bool padOn: card.index === media.focusedIndex && !media.mouseInControl
                readonly property bool lit: card.padOn || (cardArea.containsMouse && media.mouseInControl)

                width: grid.cardWidth
                height: Math.round(width * 9 / 16)
                radius: 8
                color: Theme.bgRaised
                // See RoundedCorners.qml.
                layer.enabled: true
                layer.smooth: true
                layer.effect: RoundedCorners { radius: card.radius }

                Accessible.role: Accessible.Button
                Accessible.name: (media.video ? "Play " : "Open ")
                                 + (card.modelData.name || (media.video ? "trailer " : "screenshot ") + (card.index + 1))
                Accessible.onPressAction: media.picked(card.index)

                Image {
                    anchors.fill: parent
                    asynchronous: true
                    fillMode: Image.PreserveAspectCrop
                    // Capped at the original, since Qt would otherwise upscale
                    // it on a 2x screen.
                    sourceSize: media.original.width > 0
                                ? Qt.size(Math.min(width, media.original.width / Screen.devicePixelRatio),
                                          Math.min(height, media.original.height / Screen.devicePixelRatio))
                                : undefined
                    source: card.modelData.thumb
                    opacity: status === Image.Ready ? 1.0 : 0.0
                    Behavior on opacity { NumberAnimation { duration: 300; easing.type: Easing.OutCubic } }
                }

                // The name, over a fade so it reads on any frame.
                Rectangle {
                    anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                    height: 60
                    visible: media.video && !!card.modelData.name
                    gradient: Gradient {
                        GradientStop { position: 0.0; color: "transparent" }
                        GradientStop { position: 1.0; color: Theme.overlayStrong }
                    }
                    Text {
                        anchors { left: parent.left; right: parent.right; bottom: parent.bottom
                                  leftMargin: 14; rightMargin: 14; bottomMargin: 11 }
                        text: card.modelData.name || ""
                        color: Theme.textPrimary
                        font.pixelSize: 14; font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }
                }

                Rectangle {
                    visible: media.video
                    anchors.centerIn: parent
                    width: 56; height: 56; radius: 28
                    color: card.lit ? Theme.accent : Theme.overlayButton
                    Behavior on color { ColorAnimation { duration: 120 } }
                    Image {
                        anchors.centerIn: parent
                        anchors.horizontalCenterOffset: 2
                        width: 20; height: 20
                        // The dark triangle on white, the white one on dark.
                        source: card.lit ? "assets/play.png" : "assets/play_hover.png"
                        sourceSize: Qt.size(40, 40)
                        fillMode: Image.PreserveAspectFit
                    }
                }

                Rectangle {
                    anchors.fill: parent
                    radius: card.radius
                    color: "transparent"
                    border.width: card.lit ? 3 : 0
                    border.color: Theme.focusRing
                }

                MouseArea {
                    id: cardArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: media.picked(card.index)
                }
            }
        }
    }

    TextLink {
        visible: media.count > media.fold
        text: media.expanded ? "Show fewer" : "Show all " + media.count
        onClicked: media.expanded = !media.expanded
    }
}
