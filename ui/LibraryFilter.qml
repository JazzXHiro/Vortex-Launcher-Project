import QtQuick

// What the filter panel (FilterPanel.qml) and the sort menu (SortMenu.qml) are set to, and what there is to set
// it to. The grid takes `spec` to api.libraryRows(), which does the work; the
// panel only draws this and calls the functions below.
QtObject {
    id: filter

    property var api: null
    // Whether the owned games that are not installed are in the grid, which
    // decides whether what only they have is on offer.
    property bool withOwned: false

    // ── Set by the player ────────────────────────────────────────────────────

    // "none" leaves the games in the library's own order, either way round.
    property string sortBy: "none"
    property bool descending: false

    // Ticked values per group. An empty group filters nothing.
    property var status: []
    property var modes: []
    property var genres: []
    property var platforms: []
    property var libraries: []

    // 0 where an end is at the end of the range, which leaves it open: a
    // newer game added later is then still in.
    property int yearFrom: 0
    property int yearTo: 0
    // The year slider is on the move: the grid waits for it to land.
    property bool sliding: false

    // ── What there is to tick ────────────────────────────────────────────────

    readonly property var sortOptions: [
        { value: "none",        label: "Default order" },
        { value: "name",        label: "Name" },
        { value: "rating",      label: "Rating" },
        { value: "releaseYear", label: "Release year" },
        { value: "timePlayed",  label: "Time played" },
        { value: "size",        label: "Game size" },
        { value: "timeToBeat",  label: "Time to beat" },
        { value: "dateAdded",   label: "Date added" },
        { value: "lastPlayed",  label: "Last played" }
    ]
    readonly property var statusOptions: [
        { value: "installed",    label: "Installed" },
        { value: "notInstalled", label: "Not installed" },
        { value: "favorite",     label: "Favorite" },
        { value: "played",       label: "Played" },
        { value: "finished",     label: "Finished" }
    ]
    // The first four are always listed; IGDB's own names are on the left.
    readonly property var mainModes: [
        { value: "Single player", label: "Single player" },
        { value: "Multiplayer",   label: "Multiplayer" },
        { value: "Co-operative",  label: "Cooperative" },
        { value: "Split screen",  label: "Local multiplayer" }
    ]
    property var modeOptions: filter.mainModes
    property var genreOptions: []
    property var platformOptions: []
    property var libraryOptions: []
    // Oldest and newest release year in the library, 0 with none known.
    property int yearMin: 0
    property int yearMax: 0

    // The years the panel shows.
    readonly property int fromYear: filter.yearFrom > 0
        ? Math.max(filter.yearMin, Math.min(filter.yearFrom, filter.yearMax)) : filter.yearMin
    readonly property int toYear: filter.yearTo > 0
        ? Math.max(filter.fromYear, Math.min(filter.yearTo, filter.yearMax)) : filter.yearMax

    // ── For the grid ─────────────────────────────────────────────────────────

    readonly property bool active: filter.status.length + filter.modes.length + filter.genres.length
                                   + filter.platforms.length + filter.libraries.length > 0
                                   || filter.yearFrom > 0 || filter.yearTo > 0
    readonly property bool sorted: filter.sortBy !== "none"
    // Everything as it is when Vortex starts, so there is nothing to reset.
    readonly property bool untouched: !filter.active && !filter.sorted && !filter.descending
    // How many boxes are ticked, a narrowed range of years counting as one.
    readonly property int tickCount: filter.status.length + filter.modes.length + filter.genres.length
                                     + filter.platforms.length + filter.libraries.length
                                     + (filter.yearFrom > 0 || filter.yearTo > 0 ? 1 : 0)
    readonly property var spec: ({
        sortBy: filter.sortBy, descending: filter.descending,
        status: filter.status, modes: filter.modes, genres: filter.genres,
        platforms: filter.platforms, libraries: filter.libraries,
        yearFrom: filter.yearFrom, yearTo: filter.yearTo
    })

    // Whether games that are not installed are on show, which is what the top
    // bar's "Not installed" switch says. Installed ticked by itself hides them
    // with the setting still on.
    readonly property bool showsNotInstalled: !!filter.api && filter.api.showUninstalled
        && !(filter.status.length === 1 && filter.status[0] === "installed")

    // Not Installed turned the setting on, so unticking it turns it off again.
    property bool switchedOn: false
    // True while that happens.
    property bool unticking: false

    function toggle(group, value) {
        const next = filter[group].slice()
        const at = next.indexOf(value)
        if (at >= 0)
            next.splice(at, 1)
        else
            next.push(value)
        filter[group] = next

        if (group !== "status" || value !== "notInstalled" || !filter.api)
            return
        if (at < 0 && !filter.api.showUninstalled) {
            filter.switchedOn = true
            filter.api.setShowUninstalled(true)
        } else if (at >= 0 && filter.switchedOn) {
            filter.unticking = true
            filter.api.setShowUninstalled(false)
            filter.unticking = false
        }
    }

    // The panel's Reset: the ticks, the years and the sort, which is in there too.
    function reset() {
        filter.resetFilters()
        filter.sortBy = "none"
        filter.descending = false
    }
    // The ticks and the years alone.
    function resetFilters() {
        // By way of toggle(), which gives back the setting if it was the tick
        // that turned it on.
        if (filter.status.indexOf("notInstalled") >= 0)
            filter.toggle("status", "notInstalled")
        for (const group of ["status", "modes", "genres", "platforms", "libraries"])
            if (filter[group].length > 0)
                filter[group] = []
        if (filter.yearFrom > 0 || filter.yearTo > 0) {
            // The knobs glide back.
            filter.sliding = true
            filter.yearFrom = 0
            filter.yearTo = 0
            filter.sliding = false
        }
    }

    // The "Not installed" switch. Off unticks Not Installed, through the
    // Connections below; on ticks it where Installed alone would hide them.
    function setNotInstalledShown(shown) {
        if (!filter.api)
            return
        filter.switchedOn = false
        if (shown && filter.status.length === 1 && filter.status[0] === "installed")
            filter.status = ["installed", "notInstalled"]
        filter.api.setShowUninstalled(shown)
    }

    property Connections apiWatch: Connections {
        target: filter.api
        function onShowUninstalledChanged() {
            if (filter.api.showUninstalled)
                return
            filter.switchedOn = false
            if (filter.status.indexOf("notInstalled") >= 0)
                filter.status = filter.status.filter(value => value !== "notInstalled")
        }
    }

    // Both ends at once. The one just changed is the one that gives way, so
    // from never passes to.
    function setFrom(year) {
        const at = Math.max(filter.yearMin, Math.min(year, filter.toYear))
        filter.yearFrom = at <= filter.yearMin ? 0 : at
    }
    function setTo(year) {
        const at = Math.min(filter.yearMax, Math.max(year, filter.fromYear))
        filter.yearTo = at >= filter.yearMax ? 0 : at
    }

    // Asks again what the library holds. A list is only replaced when it
    // differs, so the panel's rows are not rebuilt under the pointer.
    function refresh() {
        if (!filter.api)
            return
        const found = filter.api.libraryFacets(filter.withOwned)

        const offer = (name, values, ticked) => {
            // A ticked value stays listed when its last game leaves, or there
            // would be no way to untick it.
            const all = values.concat(ticked.filter(value => values.indexOf(value) < 0))
            const next = all.map(value => ({ value: value, label: value }))
            if (JSON.stringify(next) !== JSON.stringify(filter[name]))
                filter[name] = next
        }
        offer("genreOptions", found.genres, filter.genres)
        offer("platformOptions", found.platforms, filter.platforms)
        offer("libraryOptions", found.libraries, filter.libraries)

        const main = filter.mainModes.map(mode => mode.value)
        const modes = filter.mainModes.concat(
            found.modes.concat(filter.modes.filter(value => found.modes.indexOf(value) < 0))
                 .filter(value => main.indexOf(value) < 0)
                 .map(value => ({ value: value,
                                  label: value === "Massively Multiplayer Online (MMO)" ? "MMO" : value })))
        if (JSON.stringify(modes) !== JSON.stringify(filter.modeOptions))
            filter.modeOptions = modes

        filter.yearMin = found.yearMin
        filter.yearMax = found.yearMax
    }

    onApiChanged: filter.refresh()
    onWithOwnedChanged: filter.refresh()
}
