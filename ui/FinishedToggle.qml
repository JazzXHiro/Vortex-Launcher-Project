import QtQuick
import Vortex

// Finished and a small switch, in the action row of the previous game page.
ClassicActionButton {
    id: toggle
    property bool checked: false
    signal toggled()

    label: "Finished"
    hasSwitch: true
    active: toggle.checked
    Accessible.role: Accessible.CheckBox
    Accessible.checkable: true
    Accessible.checked: toggle.checked
    onTriggered: toggle.toggled()
}
