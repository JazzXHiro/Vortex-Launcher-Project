pragma Singleton
import QtQuick

// The launcher's palette, in one place.
//
// Every colour the UI paints comes from here. Nothing else in ui/ should carry
// a hex literal — if a new one is needed, it gets a name in this file first.
//
// The greys are three deliberate ladders — surfaces, outlines, foregrounds —
// with a step of roughly 0x18 between rungs. That step is about the smallest
// difference that still reads as intentional on a dark screen; anything finer
// looks like a mistake rather than a distinction. Adding a rung between two
// existing ones is nearly always the wrong fix, and the reason to resist it is
// concrete: this replaced a 15-rung foreground ladder in which #999999, #888888
// and #777777 were all doing the same job in three different views.
//
// Naming: `bg*` fills, `border*` outlines, `text*` foregrounds brightest to
// faintest, then the semantic accents. Where a value serves two roles it gets a
// name for each, so the two can be pulled apart later without hunting through
// call sites — bgEmphasis and borderMuted are both #2a2a2a today, and nothing
// says they have to stay that way.
QtObject {

    // ─────────────────────────────────────────────────────────────────────────
    // Surfaces, back to front
    // ─────────────────────────────────────────────────────────────────────────

    // The window itself, and the vertical gradient the mood overlay fades to.
    readonly property color bgWindow:        "black"

    // Recessed: the settings sidebar, list wells, text inputs, the wizard footer.
    readonly property color bgSunken:        "#0d0d0d"

    // A panel sitting on the window: a modal's body, a mood card, the mood picker.
    readonly property color bgPanel:         "#161616"

    // Cards, menus and rows: the tile menu, recommendation and wishlist tiles,
    // a folder row, the scrollbar track, a switch at off.
    readonly property color bgSurface:       "#161616"

    // The workhorse. Pill buttons at rest, library capsules, the hero banner,
    // and a quiet row under the cursor.
    readonly property color bgRaised:        "#242424"

    // Engaged, but not emphasised: the selected sidebar section, a hovered menu
    // item, a neutral button in the details dialog.
    readonly property color bgActive:        "#2e2e2e"

    // A control at rest on a raised panel: the profile graph's period and view.
    readonly property color bgControl:       "#242424"

    // A pill button at rest and under the pointer. Nothing outlines one, so its
    // fill alone has to stand off the page, the bar and a dialog.
    readonly property color pillRest:        "#333333"
    readonly property color pillHover:       "#444444"
    // The same on the filter panel's grey boxes.
    readonly property color pillOnBox:       "#404040"
    readonly property color pillOnBoxHover:  "#555555"

    // Emphasised by hover or focus: a tab pill, a cancel, the scan progress track.
    readonly property color bgEmphasis:      "#3a3a3a"

    // Inert, and meant to look it: an unreached step dot, a cancel that is not
    // the action being offered.
    readonly property color bgInert:         "#333333"

    // The knob on a switch that is off.
    readonly property color bgSwitchHandle:  "#555555"
    // A switch that is on: the blue track, and the dark knob on it -- the same
    // pair as the Library's "Not installed" toggle when it is on.
    readonly property color switchOnBg:      blue
    readonly property color switchOn:        inkOnBlue

    // The bar along the top, and every page's own chrome round the content.
    readonly property color bgBar:           "#161616"

    // The corners of what lights up under the pointer: a rounded rectangle for
    // every icon button and word alike, never a circle. A details page's actions
    // are cut the same.
    readonly property real hoverRadius: 8

    // Behind the bar's bare icons under the pointer, and held down: clear enough
    // for a game's banner to show through.
    readonly property color barHover:        "#29f7f7f7"
    readonly property color barPressed:      "#47f7f7f7"

    // What floats: a menu, a popover, a dialog, a toast. Lighter than the panel
    // it opens over, and always with popBorder round it.
    readonly property color bgPop:           "#1c1c1c"
    readonly property color popBorder:       "#555555"
    readonly property color popHover:        "#333333"  // a row in one, under the pointer

    // A text box: near black, with an outline that can be made out.
    readonly property color bgInput:         "#0e0e0e"
    readonly property color inputBorder:     "#777777"

    // The side menu, the one light surface.
    readonly property color menuBg:          "#d2d2d2"
    readonly property color menuInk:         "#161616"
    readonly property color menuSelected:    "#3f464c"  // the page you are on
    readonly property color menuSelectedInk: "#ffffff"
    readonly property color menuHover:       "#b0b5ba"  // under the pointer
    // The same, behind words on the dark pages: lighter than menuSelected.
    readonly property color hoverFill:       "#59626a"

    // The three dots on a capsule's overflow button — a foreground mark that
    // happens to be drawn as three Rectangles rather than as text.
    readonly property color bgDot:           "#dddddd"

    // A primary (white) button while held down.
    readonly property color bgPressed:       "#e0e0e0"

    // ─────────────────────────────────────────────────────────────────────────
    // Outlines
    // ─────────────────────────────────────────────────────────────────────────

    readonly property color borderQuiet:     "#333333"  // modal edge, inset panel
    readonly property color borderMuted:     "#2a2a2a"  // a control at rest
    readonly property color borderControl:   "#444444"  // the default outline
    readonly property color borderStrong:    "#777777"  // hovered or focused

    // The 1-px rules that split a dialog into sections. Painted as a thin
    // Rectangle rather than an outline, so it is a fill by the time it is used.
    readonly property color divider:         "#333333"

    // ─────────────────────────────────────────────────────────────────────────
    // Foregrounds, brightest to faintest
    // ─────────────────────────────────────────────────────────────────────────

    readonly property color textPrimary:     "#f7f7f7"    // headings, selected labels
    readonly property color textInverse:     "black"    // on a white or accent fill
    readonly property color textBody:        "#d2d2d2"  // body copy, card titles
    readonly property color textSecondary:   "#b4b4b4"  // labels, metadata, prose
    readonly property color textMuted:       "#a8a8a8"  // control labels, descriptions
    readonly property color textFaint:       "#8f8f8f"  // section headers, hints, counters
    readonly property color textGhost:       "#8a8a8a"  // empty states, placeholders

    // ─────────────────────────────────────────────────────────────────────────
    // Accent
    //
    // White is this launcher's accent: the active tab, a hovered button, the
    // focus ring. Two names, one value — because when the accent stops being
    // white, a focus ring and a filled button will not want the same treatment.
    // ─────────────────────────────────────────────────────────────────────────

    readonly property color accent:          "#ffffff"  // filled primary / hover
    readonly property color focusRing:       "#ffffff"  // the highlighted outline

    // The one colour that means "on": a switch, a ticked box, a filter in use,
    // a chart's line.
    readonly property color blue:            "#66c0f4"
    readonly property color inkOnBlue:       "#1b2838"  // text and marks on it
    readonly property color blueText:        "#8fd3fa"  // blue as text, on black

    // ─────────────────────────────────────────────────────────────────────────
    // Semantic
    // ─────────────────────────────────────────────────────────────────────────

    readonly property color positive:        "#27ae60"  // installed, success
    readonly property color positiveText:    "#7fe0a0"  // the INSTALLED badge label
    readonly property color playHover:       "#4ade80"  // the library card's PLAY, hovered

    readonly property color danger:          "#e74c3c"  // destructive, hovered
    readonly property color dangerRest:      "#c0392b"  // destructive at rest
    readonly property color dangerBg:        "#4a1d1a"  // uninstall while focused
    readonly property color dangerText:      "#ff8a7a"  // "delete this game's files?"

    // The verdict on a review: the card's light, then its words.
    readonly property color reviewUp:        "#4ade80"
    readonly property color reviewDown:      "#ff6b60"
    readonly property color reviewUpText:    "#8dffbe"  // "Recommended"
    readonly property color reviewDownText:  "#ff9c94"  // "Not recommended"
    readonly property color gloss:           "#ffffff"  // light caught on glass

    readonly property color caution:         "#e0a33a"  // a blocker worth acting on
    readonly property color favorite:        "#e0245e"  // the heart, when set

    readonly property color link:            "#8fd3fa"
    readonly property color linkHover:       "#c2e7fd"

    // Steam's own navy, for the button that hands off to Steam.
    readonly property color steamBg:         "#1b2838"
    readonly property color steamBgPressed:  "#132b45"
    readonly property color steamAccent:     "#66c0f4"
    // Epic's near-black and its store's sky blue, for the Epic sign-in, the
    // Epic filter and the Epic NOT INSTALLED note.
    readonly property color epicBg:          "#121212"
    readonly property color epicBgPressed:   "#202020"
    readonly property color epicAccent:      "#26bbff"
    // The light sweep across a card while Steam downloads it
    // (InstallSweep.qml): one blue, tinted towards the line and shaded away
    // from it.
    readonly property color sweepBlueTint:   "#d4e3ff"
    readonly property color sweepBlueLight:  "#6ea0ff"
    readonly property color sweepBlue:       "#1f6bff"
    readonly property color sweepBlueDeep:   "#0d3a9c"

    // ─────────────────────────────────────────────────────────────────────────
    // The wash across the bottom of a card's artwork
    //
    // A focused card fades from its cover into this, which is what the play
    // button sits on. Deep enough to carry white at full contrast, and neutral
    // so it darkens the cover without tinting it.
    // ─────────────────────────────────────────────────────────────────────────

    readonly property color artScrim:        "#000000"

    // ─────────────────────────────────────────────────────────────────────────
    // Translucent overlays
    //
    // These sit over artwork, so they are alpha rather than a flat grey — the
    // cover has to stay readable underneath.
    // ─────────────────────────────────────────────────────────────────────────

    readonly property color scrim:           "#cc000000"  // behind a modal
    readonly property color dim:             "#80000000"  // behind the settings panel
    readonly property color overlayStrong:   "#E6000000"  // the ML PICK badge
    readonly property color overlayButton:   "#B3000000"  // overflow button at rest
    readonly property color overlayMenu:     "#8C000000"  // trailer quality menu, video shows through
    readonly property color overlayPositive: "#D91e4d2f"  // the INSTALLED badge

    // The settings panel while its card-size slider is held: every fill drops
    // out and the panel is drawn as outlines, so the cards resizing behind it
    // stay in view.
    readonly property color ghostLine:       "#66ffffff"  // panel edge, controls
    readonly property color ghostLineFaint:  "#33ffffff"  // dividers, idle rows
    readonly property color ghostText:       "#b3ffffff"  // the slider's readout

    // The Library's filter panel. The boxes are a light grey at low alpha, not a
    // dark one at high: that way they stay lighter than the panel over any cover.
    readonly property color filterPanel:     "#D9000000"
    readonly property color filterBox:       "#4D8c8c8c"
    readonly property color filterBoxEdge:   "#33ffffff"  // box and panel outlines, header rules
    readonly property color filterRowHover:  "#1fffffff"  // a row or header under the pointer

    // ─────────────────────────────────────────────────────────────────────────
    // Scrollbar
    //
    // Its handle is a fill that happens to share values with the text ladder;
    // named separately so restyling text does not move the scrollbar with it.
    // ─────────────────────────────────────────────────────────────────────────

    // Translucent whites rather than greys, so the handle reads the same over
    // the dark page and over bright hero art.
    readonly property color scrollHandle:       "#40ffffff"  // idle hairline
    readonly property color scrollHandleActive: "#80ffffff"  // while scrolling
    readonly property color scrollHandleHover:  "#c0ffffff"
    readonly property color scrollHandleDown:   "white"
    readonly property color scrollHandleEdge:   "#40000000"  // keeps it off light art
    readonly property color scrollTrack:        "#12ffffff"  // hover only

    // `t` of the way from one colour to the other.
    function blend(from, to, t) {
        return Qt.rgba(from.r + (to.r - from.r) * t, from.g + (to.g - from.g) * t,
                       from.b + (to.b - from.b) * t, from.a + (to.a - from.a) * t)
    }
}
