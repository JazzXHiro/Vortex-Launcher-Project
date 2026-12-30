import QtQuick
import QtQuick.Controls
import Vortex

// The profile page, under the bar and beside the side menu, as the details pages
// are (GameDetails.qml).
Popup {
    id: profileWindow

    property bool backgrounded: false
    property bool padInControl: false
    readonly property alias page: page

    signal openPlayed(bool finishedOnly)
    signal openWishlist()

    // The room main.qml leaves the pages.
    property rect pageRect: Qt.rect(0, 0, parent ? parent.width : 0, parent ? parent.height : 0)
    x: profileWindow.pageRect.x
    y: profileWindow.pageRect.y
    width: profileWindow.pageRect.width
    height: profileWindow.pageRect.height
    padding: 0
    modal: false; focus: true
    closePolicy: Popup.NoAutoClose
    // An open menu or list is the first thing Escape closes; the name being
    // edited takes the key itself.
    Shortcut {
        sequence: "Escape"
        enabled: profileWindow.visible && !page.modal && !page.editingName
        onActivated: if (!page.handleBack()) profileWindow.close()
    }

    background: Rectangle { color: Theme.bgWindow }

    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: 160; easing.type: Easing.OutCubic }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; to: 0.0; duration: 110; easing.type: Easing.InCubic }
    }

    contentItem: ProfilePage {
        id: page
        current: profileWindow.visible
        backgrounded: profileWindow.backgrounded
        padInControl: profileWindow.padInControl
        onOpenPlayed: (finishedOnly) => {
            profileWindow.openPlayed(finishedOnly)
            profileWindow.close()
        }
        onOpenWishlist: {
            profileWindow.openWishlist()
            profileWindow.close()
        }
    }
}
