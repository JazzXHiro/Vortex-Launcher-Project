import QtQuick
import Vortex

// Play on the previous game page, and again on its scrolled bar: Play, then
// Launching on green until the game is up, then Quit, which turns red when
// pointed at with its icon and label flipped to white, then Quitting on that
// red until the game has gone. As wide as its icon and word, plus 64, like the
// current look's.
ClassicActionButton {
    id: play

    property bool launching: false
    property bool running: false
    property bool quitting: false
    readonly property bool closing: play.quitting && play.running && !play.launching
    readonly property bool quitHot: play.running && !play.busy && play.emphasized

    sidePadding: 32
    strong: true
    instant: true
    labelSize: 19
    iconSize: 16
    busy: play.launching || play.closing
    iconSource: play.busy ? ""
              : play.quitHot ? "assets/quit_hover.png"
              : play.running ? "assets/quit.png" : "assets/play.png"
    label: play.launching ? "Launching" : play.closing ? "Quitting" : play.running ? "Quit" : "Play"
    restColor: play.launching ? ClassicTheme.launching
             : play.closing ? ClassicTheme.dangerRest : ClassicTheme.accent
    hoverColor: play.launching ? ClassicTheme.launching
              : play.running ? ClassicTheme.dangerRest : ClassicTheme.accentHover
    labelColor: play.busy ? ClassicTheme.textPrimary : ClassicTheme.textInverse
    hoverLabelColor: play.busy || play.running ? ClassicTheme.textPrimary : ClassicTheme.textInverse
}
