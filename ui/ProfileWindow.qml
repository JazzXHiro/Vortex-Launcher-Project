import QtQuick
import QtQuick.Controls
import Vortex

// The profile page, over the whole window. It opens and closes the way the
// details pages do (GameDetails.qml, ImpactStage.qml); only its size differs.
Popup {
    id: profileWindow

    property bool backgrounded: false
    property bool padInControl: false
    readonly property alias page: page

    signal openPlayed(bool finishedOnly)
    signal openWishlist()

    width: parent ? parent.width : 0
    height: parent ? parent.height : 0
    padding: 0
    modal: true; focus: true
    // The launcher shades itself behind the page (ImpactStage.qml).
    dim: false
    // An open menu or list is the first thing Escape closes; the name being
    // edited takes the key itself.
    closePolicy: page.layered ? Popup.NoAutoClose : Popup.CloseOnEscape
    Shortcut {
        sequence: "Escape"
        enabled: profileWindow.visible && page.layered && !page.modal && !page.editingName
        onActivated: page.handleBack()
    }

    background: Rectangle { color: Theme.bgPanel }

    // How long the page waits, unseen, for the launcher to go black.
    property int enterDelay: 0

    enter: Transition {
        SequentialAnimation {
            PropertyAction { property: "opacity"; value: 0.0 }
            PropertyAction { property: "scale"; value: 1.06 }
            PauseAnimation { duration: profileWindow.enterDelay }
            ParallelAnimation {
                NumberAnimation { property: "opacity"; to: 1.0; duration: 260; easing.type: Easing.OutCubic }
                NumberAnimation { property: "scale"; to: 1.0; duration: 420; easing.type: Easing.OutQuint }
            }
        }
    }
    exit: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; to: 0.0; duration: 180; easing.type: Easing.InCubic }
            NumberAnimation { property: "scale"; to: 0.97; duration: 180; easing.type: Easing.InCubic }
        }
    }

    contentItem: ProfilePage {
        id: page
        current: profileWindow.visible
        landed: profileWindow.opened
        backgrounded: profileWindow.backgrounded
        padInControl: profileWindow.padInControl
        onCloseRequested: profileWindow.close()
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
