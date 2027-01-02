import QtQuick
import Vortex

// The heading over each section of a details page.
Text {
    color: ClassicTheme.textPrimary
    font.pixelSize: 20; font.bold: true
    Accessible.role: Accessible.Heading
    Accessible.name: text
}
