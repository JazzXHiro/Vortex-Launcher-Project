pragma ComponentBehavior: Bound
import QtQuick
import Vortex
import "DetailsFormat.js" as Format

// Details: the facts list. IGDB's answer first; the game's own row (library
// or recommendation) answers wherever IGDB has nothing, so a game IGDB never
// resolved still shows what the launcher knows about it.
DetailsPanel {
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
            ["Critic score", Format.criticLine(d)],
            ["User score", Format.scoreLine(d.userScore, d.userCount, "ratings")],
            ["Source", fromRow("source")]
        ].filter(function (fact) { return fact[1] !== "" })
    }

    title: "Details"

    Repeater {
        model: factsSection.facts
        delegate: Item {
            id: factRow
            required property var modelData
            width: parent ? parent.width : 0
            height: Math.max(factValue.implicitHeight, 20)
            Text {
                width: 116
                text: factRow.modelData[0]
                color: Theme.textMuted
                font.pixelSize: 15
            }
            Text {
                id: factValue
                x: 128
                width: factRow.width - 128
                text: factRow.modelData[1]
                color: Theme.textPrimary
                font.pixelSize: 15
                wrapMode: Text.WordWrap
            }
        }
    }
}
