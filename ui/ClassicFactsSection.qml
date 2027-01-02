pragma ComponentBehavior: Bound
import QtQuick
import Vortex
import "DetailsFormat.js" as Format

// DETAILS: the facts list. IGDB's answer first; the game's own row (library
// or recommendation) answers wherever IGDB has nothing, so a game IGDB never
// resolved still shows what the launcher knows about it. The scores lead, in a
// column of their own. On a silver panel.
GlossPanel {
    id: factsSection

    property var details: ({})
    // The library or recommendation row behind the page, or null.
    property var row: null

    readonly property var facts: {
        const d = factsSection.details || ({})
        // The search row that stands in while loading carries genres
        // pre-joined; the full answer carries lists.
        const join = function (list) {
            return typeof list === "string" ? list : (list || []).join(", ")
        }
        const ttb = [d.ttbHastily ? "Rushed " + d.ttbHastily : "",
                     d.ttbNormally ? "Normal " + d.ttbNormally : "",
                     d.ttbCompletely ? "Completionist " + d.ttbCompletely : ""]
                        .filter(function (part) { return !!part }).join("  ·  ")
        const row = factsSection.row
        const fromRow = function (key) {
            const value = row ? row[key] : undefined
            return (value && value !== "Unknown" && value !== "N/A") ? String(value) : ""
        }
        return [
            ["Release date", d.releaseDate || fromRow("releasedAt")],
            ["Developer", d.developers || fromRow("developer")],
            ["Publisher", d.publishers || ""],
            ["Genres", join(d.genres) || fromRow("genres")],
            ["Themes", join(d.themes)],
            ["Game modes", join(d.modes)],
            ["Perspective", join(d.perspectives)],
            ["Platforms", join(d.platforms)],
            ["Time to beat", ttb || fromRow("timeToBeat")],
            ["Source", fromRow("source")]
        ].filter(function (fact) { return fact[1] !== "" })
    }

    // What critics and players made of it, each a number out of a hundred with
    // who gave it. The overall rating only stands in where there is neither.
    readonly property var scores: {
        const d = factsSection.details || ({})
        const row = factsSection.row
        const out = []
        if (d.metascore > 0)
            out.push({ score: d.metascore, by: "Critics", from: "Metascore" })
        else if (d.criticScore > 0)
            out.push({ score: Math.round(d.criticScore), by: "Critics",
                       from: d.criticCount > 0 ? Format.compact(d.criticCount)
                             + (d.criticCount === 1 ? " review on IGDB" : " reviews on IGDB") : "IGDB" })
        if (d.userScore > 0)
            out.push({ score: Math.round(d.userScore), by: "IGDB users",
                       from: d.userCount > 0 ? Format.compact(d.userCount)
                             + (d.userCount === 1 ? " rating" : " ratings") : "" })
        const overall = d.totalRating > 0 ? d.totalRating : (row && row.rating > 0 ? row.rating : 0)
        if (out.length === 0 && overall > 0)
            out.push({ score: Math.round(overall), by: "Rating", from: "" })
        return out
    }
    readonly property bool hasContent: factsSection.facts.length > 0 || factsSection.scores.length > 0

    title: "DETAILS"

    Item {
        id: sheet
        width: parent.width
        height: sheet.wide ? Math.max(scoreList.implicitHeight, firstFacts.implicitHeight - 9,
                                      secondFacts.implicitHeight - 9)
                           : secondFacts.y + secondFacts.implicitHeight

        // The scores and two columns of facts side by side, or one under the
        // other when there is no room.
        readonly property bool wide: width >= 900
        readonly property int gap: 40
        readonly property bool scored: factsSection.scores.length > 0
        readonly property real factsX: sheet.wide && sheet.scored ? 200 + sheet.gap : 0
        readonly property real columnWidth: sheet.wide ? (sheet.width - sheet.factsX - sheet.gap) / 2
                                                       : sheet.width
        readonly property int half: Math.ceil(factsSection.facts.length / 2)

        Flow {
            id: scoreList
            width: sheet.wide ? 200 : sheet.width
            visible: sheet.scored
            spacing: sheet.wide ? 18 : 40

            Repeater {
                model: factsSection.scores
                delegate: Column {
                    id: scoreItem
                    required property var modelData
                    width: sheet.wide ? 200 : implicitWidth

                    Row {
                        spacing: 6
                        Text {
                            id: scoreNumber
                            text: scoreItem.modelData.score
                            color: ClassicTheme.textPrimary
                            font.pixelSize: 32; font.bold: true
                        }
                        Text {
                            anchors.baseline: scoreNumber.baseline
                            text: "/ 100"
                            color: ClassicTheme.onSilverLabel
                            font.pixelSize: 16; font.weight: Font.Medium
                        }
                    }
                    Text {
                        text: scoreItem.modelData.by
                        color: ClassicTheme.onSilverText
                        font.pixelSize: 15
                    }
                    Text {
                        visible: text !== ""
                        text: scoreItem.modelData.from
                        color: ClassicTheme.onSilverLabel
                        font.pixelSize: 14
                    }
                }
            }
        }

        FactColumn {
            id: firstFacts
            x: sheet.factsX
            y: sheet.wide || !sheet.scored ? -9 : scoreList.implicitHeight + 11
            width: sheet.columnWidth
            facts: factsSection.facts.slice(0, sheet.half)
        }
        FactColumn {
            id: secondFacts
            x: sheet.wide ? sheet.factsX + sheet.columnWidth + sheet.gap : 0
            y: sheet.wide ? -9 : firstFacts.y + firstFacts.implicitHeight
            width: sheet.columnWidth
            facts: factsSection.facts.slice(sheet.half)
            // Stacked, it carries the first half on.
            continued: !sheet.wide
        }
    }

    component FactColumn: Column {
        id: list
        property var facts: []
        property bool continued: false
        Repeater {
            model: list.facts
            delegate: ClassicInfoRow {
                required property var modelData
                required property int index
                label: modelData[0]
                value: modelData[1]
                labelWidth: 118
                ruled: index > 0 || list.continued
            }
        }
    }
}
