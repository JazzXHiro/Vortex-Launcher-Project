.pragma library

// Text helpers shared by the details pages (BrowseDetails.qml, GameDetails.qml)
// and the sections they share.

// 1234 -> "1.2k", 2500000 -> "2.5M".
function compact(n) {
    if (n >= 1000000) return (n / 1000000).toFixed(1) + "M"
    if (n >= 1000) return (n / 1000).toFixed(1) + "k"
    return String(n)
}

// "87 / 100  (1.2k critics)", or "" when there is no score.
function scoreLine(score, count, noun) {
    if (!score || score <= 0) return ""
    return Math.round(score) + " / 100" + (count > 0 ? "  (" + compact(count) + " " + noun + ")" : "")
}

// The critic score of a browseDetails map: Metacritic's, which Steam gives for
// many of its games, else IGDB's own average. Named, since the two differ.
function criticLine(details) {
    if (details.metascore > 0) return details.metascore + " / 100  (Metascore)"
    return scoreLine(details.criticScore, details.criticCount,
                     details.criticCount === 1 ? "IGDB critic" : "IGDB critics")
}

// Steam review text is BBCode; drop the tags rather than show them.
function plainReview(text) {
    return String(text || "")
        .replace(/\[\/?[a-z0-9*]+(=[^\]]*)?\]/gi, "")
        .replace(/\n{3,}/g, "\n\n")
        .trim()
}
