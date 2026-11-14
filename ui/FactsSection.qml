pragma ComponentBehavior: Bound
import QtQuick
import Vortex
import "DetailsFormat.js" as Format

// DETAILS: the facts list. IGDB's answer first; the game's own row (library
// or recommendation) answers wherever IGDB has nothing, so a game IGDB never
// resolved still shows what the launcher knows about it. On a silver panel.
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
        const rating = d.totalRating > 0 ? d.totalRating
                     : (row && row.rating > 0 ? row.rating : 0)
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
            ["Rating", row && rating > 0 ? rating.toFixed(1) + " / 100" : ""],
            ["Critic score", Format.scoreLine(d.criticScore, d.criticCount, "critics")],
            ["User score", Format.scoreLine(d.userScore, d.userCount, "ratings")],
            ["Source", fromRow("source")]
        ].filter(function (fact) { return fact[1] !== "" })
    }

    title: "DETAILS"

    Column {
        width: parent.width
        spacing: 14

        Flow {
            id: factsFlow
            width: parent.width
            spacing: 0

            // One column of facts, or two side by side once there is room.
            readonly property int columns: width >= 900 ? 2 : 1
            // The gap between the two columns, taken off each row's right.
            readonly property int gutter: columns > 1 ? 32 : 0

            Repeater {
                model: factsSection.facts
                delegate: Item {
                    id: factRow
                    required property var modelData
                    required property int index
                    width: Math.floor(factsFlow.width / factsFlow.columns)
                    height: Math.max(factValue.implicitHeight, 20) + 20

                    // A hairline over every row but the first in its column,
                    // so the list reads as a spec sheet rather than loose text.
                    Rectangle {
                        visible: factRow.index >= factsFlow.columns
                        width: factRow.width - factsFlow.gutter; height: 1
                        color: Theme.onSilverRule
                    }
                    Text {
                        y: 10
                        width: 140
                        text: factRow.modelData[0]
                        color: Theme.onSilverLabel
                        font.pixelSize: 14
                    }
                    Text {
                        id: factValue
                        x: 156; y: 10
                        width: factRow.width - 156 - factsFlow.gutter
                        text: factRow.modelData[1]
                        color: Theme.textBody
                        font.pixelSize: 14
                        wrapMode: Text.WordWrap
                    }
                }
            }
        }
    }
}
