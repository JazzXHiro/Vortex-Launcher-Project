pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import Vortex

Window {
    id: root
    width: 1920; height: 1080; visible: true; title: "Vortex Launcher"; color: Theme.bgWindow

    property string activeFilter: "All"
    property string activeTab: "Library"
    property var api: vortexApi

    // The top bar's search box. One query for whichever tab is showing, and
    // cleared on every tab switch -- a filter left over from another list
    // would make this one look half empty for no visible reason.
    property string searchText: ""
    // When the query was last typed or the tab last switched. The cards on
    // show then, and any made just after, rise and fade in one after
    // another, as on Browse; a heart rebuilding Favorites or a rescan leaves
    // it alone, so those cards simply appear.
    property double popStamp: 0
    readonly property bool searchable:
        root.activeTab === "Library" || root.activeTab === "Favorites"
        || root.activeTab === "Wishlist" || root.activeTab === "Played"

    // True while the launcher is minimised, or a game it launched has had the
    // screen for a while (background_trim.h). Every cover lets go of its image
    // then, so the game gets the memory; they come back from their thumbnails
    // the moment the launcher is in front again.
    readonly property bool backgrounded:
        typeof backgroundTrim !== "undefined" && backgroundTrim ? backgroundTrim.backgrounded : false

    // A grid cover, read through the thumbnail provider (cover_thumb_provider.h):
    // a small pre-scaled copy on disk instead of decoding the full PNG, or
    // downloading the remote one, every time a card scrolls in. Anything that
    // is not a file or web URL is returned as is.
    function coverThumb(url) {
        if (root.backgrounded)
            return ""
        const text = String(url || "")
        if (typeof coverThumbs === "undefined" || !coverThumbs
                || !/^(file|https?):/i.test(text))
            return text
        return "image://coverthumb/" + encodeURIComponent(text)
    }

    // Same rule as make_canonical() in game_manager.cpp: lowercase
    // alphanumerics only, so "stick fight the" finds "Stick Fight: The Game".
    function canonical(text) {
        return String(text || "").toLowerCase().replace(/[^a-z0-9]/g, "")
    }

    function matchesSearch(names) {
        const query = root.searchText.trim().toLowerCase()
        if (query === "") return true
        const wanted = root.canonical(query)
        for (let i = 0; i < names.length; i++) {
            const name = String(names[i] || "")
            if (name.toLowerCase().indexOf(query) >= 0) return true
            if (wanted !== "" && root.canonical(name).indexOf(wanted) >= 0) return true
        }
        return false
    }

    // True once RESET LIKES has been clicked and is showing its confirm step.
    property bool resetLikesArmed: false

    // Whether IGDB keys are present, which is what decides which Discover
    // empty state to show. credentialStatus() is a plain invokable rather than
    // a property, so QML cannot track it -- this mirrors it and is refreshed
    // on the signal the bridge emits when the keys are written.
    property bool igdbConfigured: false

    // Tracks whether IGDB is USABLE, not merely configured. The Discover
    // empty state used to key off presence alone, so a user whose keys Twitch
    // had rejected was told to go and play more games.
    property bool igdbWorking: false

    function refreshCredentialState() {
        if (!root.api) return
        const status = root.api.credentialStatus()
        root.igdbConfigured = status && status.igdb === true
        root.igdbWorking = root.igdbConfigured && status.igdbWorks === true
    }

    Connections {
        target: root.api
        function onCredentialsChanged() { root.refreshCredentialState() }
        // A refreshed ranking pops in like a tab switch, but only while it
        // is on show -- the stamp would otherwise replay whatever tab is up.
        // Cards rebuilt before this runs replay on the stamp; cards rebuilt
        // after it see a fresh one.
        //
        // The list also re-emits when art or metadata is patched into a
        // pick in place, which must not replay the tab. A finished ranking
        // is the one emit that comes straight after loading ends.
        function onRecommendationLoadingChanged() {
            if (!root.api.isRecommendationLoading)
                root.rankingDoneAt = Date.now()
        }
        function onRecommendationListChanged() {
            if (root.activeTab === "Recommendations"
                && Date.now() - root.rankingDoneAt <= 250)
                root.popStamp = Date.now()
        }
    }
    property double rankingDoneAt: 0

    // ─────────────────────────────────────────────────────────────────────────
    // Controller navigation
    //
    // controller_support.cpp emits intent signals; the routing below decides
    // what each one means for whatever is currently on top. Selection lives in
    // the grids' currentIndex, which stays at -1 — and therefore invisible —
    // until the pad is actually used, so mouse users never see a focus ring.
    // ─────────────────────────────────────────────────────────────────────────
    property var pad: controller
    property bool padActive: false
    property int focusedMood: -1

    // Mood ids in the order the cards appear on screen. focusedMood holds an
    // id, not a position, so the pad has to step through this rather than do
    // arithmetic on the id itself — Neutral is shown first but is id 3, so
    // `(focusedMood + step) % 4` would land on ids that are not where the user
    // sees them. Adding a mood means adding it here and nowhere else.
    readonly property var moodOrder: [3, 0, 1, 2]
    readonly property var filters: ["All", "Steam", "Epic", "Switch", "Local"]
    // NOT INSTALLED adds owned Steam and Epic games, so it belongs only on the
    // filters those can show on.
    readonly property bool filterHasStores: root.activeFilter !== "Local" && root.activeFilter !== "Switch"

    // Exactly one input owns the highlights at a time. A cursor parked on a
    // card keeps reporting containsMouse forever, so without this the mouse
    // leaves a second selector sitting behind the one the pad is moving.
    // The pad claims control when it acts and loses it the moment the mouse
    // moves — the same flag that hides and restores the pointer.
    readonly property bool padInControl: root.pad ? root.pad.padInControl : false
    readonly property bool mouseInControl: !root.padInControl
    readonly property bool padConnected: root.pad ? root.pad.connected : false

    // The controller hints (the bottom strip and the top bar's button marks)
    // stay out of the way until Start is held for three seconds (a tap is
    // still the settings panel), then show for a few seconds. Holding it
    // again while they show starts the time over. The search box's Y and the
    // cards' X are always on with a pad.
    property bool hintsRevealed: false
    readonly property bool padHintsShown: root.hintsRevealed && root.padInControl
    Timer {
        id: hintsTimer
        interval: 5000
        onTriggered: root.hintsRevealed = false
    }
    function revealHints() {
        root.padActive = true
        root.hintsRevealed = true
        hintsTimer.restart()
    }

    // The library card under the mouse, whose title cursorTitle draws under
    // the pointer. Set and cleared by the card itself; a card destroyed while
    // hovered (scrolled out, filtered away) drops back to null on its own.
    property Item hoveredCard: null

    // The settings panel walks its own controls (SettingsWindow.qml's pad*
    // functions), so while it is up the pad's input goes there and nowhere
    // else.
    //
    // isLoading used to gate this too, back when a modal overlay covered the
    // whole window during a scan. The scan now publishes the library before it
    // starts fetching details and artwork, so there IS something worth
    // steering while it runs, and blocking the pad would make the controller
    // the one input that still cannot use the app.
    readonly property bool padBlocked: settingsWindow.visible

    // Which recommendation section the pad is steering. The tab shows two
    // independently ranked lists, so "the grid" is ambiguous there.
    property string recFocus: "library"

    // The section grids live inside a Repeater, so they cannot be reached by
    // id from out here; each registers itself on creation instead.
    property var libraryPickGridRef: null
    property var discoverGridRef: null
    // The platform picker's "ON YOUR PLATFORMS" row; empty unless a platform
    // is ticked in Settings.
    property var consoleGridRef: null

    // Recommendation sections top to bottom, as the pad walks them.
    readonly property var recSections: ["library", "discover", "console"]
    function recGrid(key) {
        return key === "discover" ? root.discoverGridRef
             : key === "console" ? root.consoleGridRef
             : root.libraryPickGridRef
    }

    // Game card size, from the slider in Settings. While the slider is held
    // the panel previews through cardScalePreview and only the release
    // reaches the bridge, so a drag does not write settings.json per step.
    // Every card grid -- Library, Discover, Wishlist, Browse -- sizes from
    // these; the Browse rail keeps its own fixed size.
    readonly property real cardScale: settingsWindow.cardScalePreview > 0
                                      ? settingsWindow.cardScalePreview
                                      : (root.api ? root.api.cardScale : 0.85)
    readonly property int cardCoverWidth: Math.round(240 * root.cardScale)
    readonly property int cardCoverHeight: Math.round(root.cardCoverWidth * 1.5)
    readonly property int cardMinCellWidth: Math.round(280 * root.cardScale)

    // Settings > UI > Hide game names: the name and store mark under the
    // Library, Favorites and Played covers go. Library cards carry nothing else
    // below the cover, so that grid also closes up the room the title had.
    readonly property bool hideCardTitles: !root.api || root.api.hideCardTitles
    readonly property bool coverOnlyCards: root.hideCardTitles && root.activeTab === "Library"

    // The Recommendations, Wishlist and Browse pages are built the first time
    // their tab is opened (see their Loaders in the StackLayout), so each of
    // these is null until then.
    readonly property var recFlick: recLoader.item ? recLoader.item.flick : null
    readonly property var wishlistView: wishlistLoader.item ? wishlistLoader.item.grid : null
    readonly property var browseView: browseLoader.item

    // Builds the page behind a tab if it has not been built yet. Synchronous,
    // so the page exists by the time anything below asks for it.
    function ensurePage(tab) {
        if (tab === "Recommendations") recLoader.visited = true
        else if (tab === "Wishlist") wishlistLoader.visited = true
        else if (tab === "Browse") browseLoader.visited = true
    }

    function currentGrid() {
        if (root.activeTab === "Recommendations") {
            const grid = root.recGrid(root.recFocus)
            return grid ? grid : gameGrid
        }
        if (root.activeTab === "Wishlist" && root.wishlistView)
            return root.wishlistView
        if (root.activeTab === "Browse" && root.browseView)
            return root.browseView.grid
        // Library, Favorites and Played are the same grid with a different
        // model. Played reuses it rather than declaring its own so the cards
        // cannot drift out of step with the library's size.
        return gameGrid
    }

    // The Recommendations sections are grids sized to their content inside
    // one outer Flickable, so their own positionViewAtIndex has nothing to
    // scroll: the outer page has to be moved to the card instead. A card in a
    // section's first row brings the section's heading along with it.
    NumberAnimation {
        id: recScroll
        property: "contentY"
        duration: 240
        easing.type: Easing.OutCubic
    }
    function revealRecCard(grid, index) {
        const flick = root.recFlick
        if (!flick || !grid || index < 0)
            return
        const columns = Math.max(1, grid.columns)
        const row = Math.floor(index / columns)
        const firstRow = row === 0
        // The section's column (heading included) for the first row.
        const anchor = firstRow && grid.parent ? grid.parent : grid
        const top = anchor.mapToItem(flick.contentItem, 0, firstRow ? 0 : row * grid.cellHeight).y
        const bottom = grid.mapToItem(flick.contentItem, 0, (row + 1) * grid.cellHeight).y
        const current = recScroll.running ? recScroll.to : flick.contentY
        const limit = Math.max(0, flick.contentHeight + flick.bottomMargin - flick.height)
        let target = current
        if (top < current)
            target = top
        else if (bottom > current + flick.height)
            target = bottom - flick.height
        target = Math.max(0, Math.min(limit, target))
        if (Math.abs(target - current) < 1)
            return
        recScroll.stop()
        recScroll.target = flick
        recScroll.to = target
        recScroll.start()
    }

    // Index maths rather than GridView's own moveCurrentIndex* calls: those
    // refuse to move at all when the target cell does not exist, so a card in
    // column 3 could never step onto a final row holding only two games.
    function padGrid(direction) {
        const grid = root.currentGrid()
        if (grid.count === 0)
            return
        if (grid.currentIndex < 0) {   // first press only wakes the highlight
            grid.currentIndex = 0
            if (root.activeTab === "Recommendations")
                root.revealRecCard(grid, 0)
            return
        }
        // Browse's rails are one row each: up and down cross to the other
        // rail rather than moving along one. GridView has no orientation, so
        // grids never stop here.
        if (grid.orientation === ListView.Horizontal
            && (direction === "up" || direction === "down")) {
            if (root.browseView)
                root.browseView.stepRail(direction)
            return
        }

        // The grid's own count. Re-deriving it from width/cellWidth worked
        // only while cellWidth was fixed; now that the cells stretch, the
        // grid is the one thing that knows.
        const columns = Math.max(1, grid.columns)
        let target = grid.currentIndex

        if (direction === "left") {
            target -= 1
        } else if (direction === "right") {
            target += 1
        } else if (direction === "up") {
            target -= columns
        } else if (direction === "down") {
            target += columns
            // A short final row would otherwise swallow the press. Land on the
            // last game instead of refusing to leave the row above it.
            if (target >= grid.count && grid.currentIndex < grid.count - 1)
                target = grid.count - 1
        }

        // Running off the end of one recommendation section steps into the
        // next non-empty one rather than refusing to move, so every list is
        // reachable -- skipping a section with nothing in it (the platforms
        // row when none is ticked).
        if (root.activeTab === "Recommendations") {
            const here = root.recSections.indexOf(root.recFocus)
            const step = (target >= grid.count && direction === "down") ? 1
                       : (target < 0 && direction === "up") ? -1 : 0
            for (let i = here + step; step !== 0 && i >= 0 && i < root.recSections.length; i += step) {
                const next = root.recGrid(root.recSections[i])
                if (!next || next.count === 0)
                    continue
                root.recFocus = root.recSections[i]
                const land = step > 0 ? 0 : next.count - 1
                next.currentIndex = land
                root.revealRecCard(next, land)
                return
            }
        }

        if (target < 0 || target >= grid.count)
            return
        grid.currentIndex = target
        if (root.activeTab === "Recommendations")
            root.revealRecCard(grid, target)
        else
            grid.positionViewAtIndex(target, GridView.Contain)
    }

    function controllerNavigate(direction) {
        root.padActive = true
        if (settingsWindow.visible) {
            settingsWindow.padNavigate(direction)
            return
        }
        if (root.padBlocked)
            return
        if (moodOverlay.visible) {
            if (direction !== "left" && direction !== "right")
                return
            const step = direction === "right" ? 1 : -1
            const order = root.moodOrder
            if (root.focusedMood < 0) {
                root.focusedMood = order[0]      // first press lands on Neutral
            } else {
                const at = order.indexOf(root.focusedMood)
                root.focusedMood = order[(at + step + order.length) % order.length]
            }
            return
        }
        // Modal over everything it can be opened from.
        if (installPicker.visibleNow) {
            installPicker.navigate(direction)
            return
        }
        // Above the grid, below the details page: the menu only ever opens
        // over the cards, never on top of a page that is already open.
        if (tileMenu.visible) {
            tileMenu.navigate(direction)
            return
        }
        if (browseDetails.visible) {
            browseDetails.navigate(direction)
            return
        }
        if (detailPopup.visible) {
            detailPopup.navigate(direction)
            return
        }
        root.padGrid(direction)
    }

    function controllerAccept() {
        root.padActive = true
        if (settingsWindow.visible) {
            settingsWindow.padAccept()
            return
        }
        if (root.padBlocked)
            return
        if (moodOverlay.visible) {
            if (root.focusedMood < 0)
                root.focusedMood = root.moodOrder[0]   // wake on Neutral, not id 0
            else
                moodOverlay.chooseMood(root.focusedMood)
            return
        }
        if (installPicker.visibleNow) {
            installPicker.accept()
            return
        }
        if (tileMenu.visible) {
            tileMenu.activateFocused()
            return
        }
        if (browseDetails.visible) {
            browseDetails.activateFocusedAction()
            return
        }
        if (detailPopup.visible) {
            detailPopup.activateFocusedAction()
            return
        }

        const grid = root.currentGrid()
        if (grid.currentIndex < 0 || grid.currentIndex >= grid.count)
            return
        // currentItem is the live delegate; the model is the fallback for the
        // rare frame where it has not been created yet.
        const game = (grid.currentItem && grid.currentItem.modelData)
                   ? grid.currentItem.modelData
                   : grid.model[grid.currentIndex]
        if (!game)
            return

        // Whichever page opens, it opens from this card.
        launcherStage.aimAt(grid.currentItem)

        // Browse results open their own page: they are IGDB rows, not games
        // any of the lists GameDetails resolves from would know about.
        if (root.activeTab === "Browse") {
            browseDetails.focusedAction = 0
            browseDetails.openFor(game)
            return
        }

        // liveName is the library delegate's resolved title; the Discover
        // grid has no such property and its names never change under it.
        const name = (grid.currentItem && grid.currentItem.liveName)
                   ? grid.currentItem.liveName
                   : game.name

        // Every tab but Library opens the Browse-style page, by name:
        // Recommendations, Favorites, Wishlist and Played, owned or not. It
        // shows Play or Check on Steam itself. A NOT INSTALLED library card
        // goes there too, as the mouse does: it is what offers INSTALL.
        if (root.activeTab !== "Library" || game.notInstalled === true) {
            browseDetails.focusedAction = 0
            browseDetails.openForGame(name, root.activeTab)
            return
        }

        detailPopup.launchOrigin = root.activeTab
        detailPopup.selectedGameName = name
        detailPopup.focusedAction = detailPopup.firstAction
        detailPopup.open()
    }

    // Start a game from its card, without going through the details page.
    // Origin is the tab it was started from, the same thing GameDetails passes,
    // so the recommender records where the launch came from.
    function playGame(name) {
        if (!root.api || !name)
            return
        root.api.launchGameFrom(name, root.activeTab)
    }

    // X — the pad's equivalent of the PLAY button on a card. A still opens the
    // details page and R3 still opens the tile menu; this is the shortcut past
    // both. Guarded like the others: whatever is open on top owns the input.
    function controllerPlay() {
        root.padActive = true
        // X in Settings is its own shortcut (add a folder on Directories).
        if (settingsWindow.visible) {
            settingsWindow.padX()
            return
        }
        if (root.padBlocked || moodOverlay.visible || installPicker.visibleNow
            || detailPopup.visible || tileMenu.visible || browseDetails.visible)
            return
        if (root.activeTab === "Recommendations" || root.activeTab === "Wishlist"
            || root.activeTab === "Browse")
            return
        if (gameGrid.currentIndex < 0 || !gameGrid.currentItem)
            return
        // The delegate decides: it no-ops for a Played row whose files are gone.
        gameGrid.currentItem.play()
    }

    // R3 — the pad's equivalent of clicking a card's overflow button. Only the
    // library grid has one; the recommendation and wishlist cards are unchanged.
    function controllerOptions() {
        root.padActive = true
        if (root.padBlocked || moodOverlay.visible || detailPopup.visible
            || browseDetails.visible || installPicker.visibleNow)
            return
        if (tileMenu.visible) {                      // pressing it again closes it
            tileMenu.close()
            return
        }
        if (root.activeTab === "Recommendations" || root.activeTab === "Wishlist"
            || root.activeTab === "Browse")
            return
        if (gameGrid.currentIndex < 0 || !gameGrid.currentItem)
            return
        gameGrid.currentItem.openTileMenu()
        tileMenu.focusedItem = 0                     // the pad opens with a selection
    }

    // B — one level back from wherever we are.
    function controllerBack() {
        root.padActive = true
        if (settingsWindow.visible) {
            // One level at a time: an open dropdown, then the page back to
            // the section list, and only from there the panel itself.
            if (!settingsWindow.padBack())
                settingsWindow.close()
            return
        }
        // A search box the pad put the caret in lets go of it first.
        if (librarySearch.editing) {
            librarySearch.release()
            return
        }
        if (root.activeTab === "Browse" && root.browseView && root.browseView.searchEditing) {
            root.browseView.releaseSearch()
            return
        }
        if (root.padBlocked || moodOverlay.visible)
            return                                   // nothing sits above the mood picker
        if (installPicker.visibleNow) {
            installPicker.close()
            return
        }
        if (tileMenu.visible) {
            // Back drops the confirm step first, exactly as it does on the
            // details page, and only closes the menu once there is none.
            if (!tileMenu.handleBack())
                tileMenu.close()
            return
        }
        if (browseDetails.visible) {
            // A screenshot open full size is the level to come back from.
            if (!browseDetails.handleBack())
                browseDetails.close()
            return
        }
        if (detailPopup.visible) {
            // The details page eats Back itself when its uninstall confirm is
            // showing — that step is the "one level" to come back from.
            if (!detailPopup.handleBack())
                detailPopup.close()
            return
        }
        if (root.activeTab !== "Library")
            root.activeTab = "Library"
    }

    // LB / RB — step through ALL / STEAM / EPIC / OTHERS.
    function cycleFilter(step) {
        root.padActive = true
        if (root.activeTab !== "Library" || root.padBlocked
                || detailPopup.visible || moodOverlay.visible
                || browseDetails.visible || tileMenu.visible || installPicker.visibleNow)
            return
        const i = root.filters.indexOf(root.activeFilter)
        root.activeFilter = root.filters[(i + step + root.filters.length) % root.filters.length]
    }

    // Select button — step through the tabs. This used to be a two-way toggle
    // between Library and Recommendations; with more tabs a toggle would leave
    // the rest unreachable from the pad entirely.
    readonly property var tabs: ["Library", "Recommendations", "Browse", "Favorites", "Wishlist", "Played"]

    // LT / RT — the previous or next tab, wrapping round.
    function cycleTab(step) {
        root.padActive = true
        if (root.padBlocked || detailPopup.visible || moodOverlay.visible
            || browseDetails.visible || tileMenu.visible || installPicker.visibleNow)
            return

        const i = root.tabs.indexOf(root.activeTab)
        root.activeTab = root.tabs[(i + step + root.tabs.length) % root.tabs.length]

        // Deliberately does NOT reload. Merely looking at the tab is not a
        // reason to reshuffle what is on it; the list changes when you ask
        // (refresh), when the app starts, or when you actually played
        // something.
        if (root.activeTab === "Recommendations")
            root.recFocus = "library"
    }

    // Y — into the tab's search box (Browse's own on Browse), or out of it
    // again. Typing is the keyboard's job; the pad keeps steering the grid
    // underneath while the box holds the query. Recommendations has no search
    // box; there Y is its REFRESH button.
    function controllerSearch() {
        root.padActive = true
        if (root.padBlocked || moodOverlay.visible || installPicker.visibleNow
            || detailPopup.visible || browseDetails.visible || tileMenu.visible)
            return
        if (root.activeTab === "Recommendations") {
            refreshButton.refresh()
            return
        }
        if (root.activeTab === "Browse") {
            if (!root.browseView)
                return
            if (root.browseView.searchEditing) root.browseView.releaseSearch()
            else root.browseView.focusSearch()
            return
        }
        if (!root.searchable)
            return
        if (librarySearch.editing) librarySearch.release()
        else librarySearch.focusField()
    }

    // LB + Y — on the library details page, the folder button beside the
    // game's path. Nothing on the grid: a card's menu is R3.
    function controllerQuickMenu() {
        root.padActive = true
        if (root.padBlocked || moodOverlay.visible || installPicker.visibleNow
            || browseDetails.visible)
            return
        if (detailPopup.visible)
            detailPopup.openFolder()
    }

    // LB + X — the Library's NOT INSTALLED switch. Not on OTHERS, which
    // hides the switch: nothing it adds is an OTHERS game.
    function controllerToggleNotInstalled() {
        root.padActive = true
        if (root.padBlocked || moodOverlay.visible || installPicker.visibleNow
            || detailPopup.visible || browseDetails.visible || tileMenu.visible)
            return
        if (root.activeTab !== "Library" || !root.filterHasStores || !root.api)
            return
        root.api.setShowUninstalled(!root.api.showUninstalled)
    }

    // Start — the settings panel, or shut it again.
    function controllerSettings() {
        root.padActive = true
        if (settingsWindow.visible) {
            settingsWindow.close()
            return
        }
        if (moodOverlay.visible || installPicker.visibleNow || firstRunWizard.opened)
            return
        if (tileMenu.visible)
            tileMenu.close()
        settingsWindow.open()
        settingsWindow.padReset()
    }

    // Right stick — the settings sliders, or scrolling a details page.
    function controllerAdjust(direction) {
        root.padActive = true
        if (settingsWindow.visible) {
            settingsWindow.padAdjust(direction)
            return
        }
        if (root.padBlocked || moodOverlay.visible || installPicker.visibleNow || tileMenu.visible)
            return
        if (browseDetails.visible)
            browseDetails.scrollStep(direction)
        else if (detailPopup.visible)
            detailPopup.scrollStep(direction)
    }

    onActiveFilterChanged: gameGrid.currentIndex = root.padActive ? 0 : -1
    onActiveTabChanged: {
        root.ensurePage(root.activeTab)
        root.popStamp = Date.now()
        root.searchText = ""
        // Typing is the only thing to do on an empty Browse tab, so the box
        // takes the keyboard straight away. The pad never reads keys, so this
        // costs a controller user nothing.
        if (root.activeTab === "Browse" && !root.padActive && root.browseView)
            root.browseView.focusSearch()
        const grid = root.currentGrid()
        if (root.padActive && grid.currentIndex < 0 && grid.count > 0)
            grid.currentIndex = 0
    }

    Connections {
        target: root.pad
        function onNavigate(direction)      { root.controllerNavigate(direction) }
        function onAccept()                 { root.controllerAccept() }
        function onCancel()                 { root.controllerBack() }
        function onFilterPrevious()         { root.cycleFilter(-1) }
        function onFilterNext()             { root.cycleFilter(1) }
        function onTabPrevious()            { root.cycleTab(-1) }
        function onTabNext()                { root.cycleTab(1) }
        function onShowHints()              { root.revealHints() }
        function onOptions()                { root.controllerOptions() }
        function onPlay()                   { root.controllerPlay() }
        function onSearch()                 { root.controllerSearch() }
        function onQuickMenu()              { root.controllerQuickMenu() }
        function onToggleNotInstalled()     { root.controllerToggleNotInstalled() }
        function onSettings()               { root.controllerSettings() }
        function onAdjust(direction)        { root.controllerAdjust(direction) }
    }

    // The tile overflow menu. One instance for the whole grid -- see TileMenu.qml.
    TileMenu {
        id: tileMenu
        api: root.api
        // The page itself, not the window: the window's content item also
        // holds the popup overlay, and a backdrop captured from that would
        // blur the menu back into itself.
        backdropItem: pageContent

        // Removing rebuilds gameList, and the grid binds to that as a plain JS
        // array -- GridView answers a new array by throwing the scroll position
        // away, which sent the user back to the top of the library every time
        // they removed a card. Same fix the details page uses for hearts: pin
        // where the grid was and let its own restoreScroll() re-assert that as
        // the new rows settle.
        onRemoveRequested: (name, installDir) => {
            gameGrid.restoreY = gameGrid.contentY
            if (root.api)
                root.api.removeFromLibrary(name, installDir)
            releaseScrollPin.restart()
        }

        // Same pin again: a local uninstall drops the row at once, and a Steam
        // one drops it when Steam finishes.
        onUninstallRequested: (name) => {
            gameGrid.restoreY = gameGrid.contentY
            if (root.api)
                root.api.uninstallGame(name)
            releaseScrollPin.restart()
        }

        // Hearting patches the row in place, but un-hearting on Favorites
        // takes the card off that grid -- pin for it, and close the menu
        // rather than leave it hanging off a card that is no longer there.
        onLikeRequested: (name) => {
            gameGrid.restoreY = gameGrid.contentY
            const wasLiked = tileMenu.liked
            if (root.api)
                root.api.updatePreference(name, 1.0)
            releaseScrollPin.restart()
            if (wasLiked && root.activeTab === "Favorites")
                tileMenu.close()
        }
    }

    // Lets go of that pin once the grid has settled. contentHeight is not final
    // when countChanged fires, so it cannot be dropped on the line after the
    // call; leaving it set for good would snap a later filter or tab change
    // back to a position that no longer means anything.
    // Laid over the page while the tile menu is open, which is not modal so
    // the wheel still reaches the page. Eats the press that closes the menu
    // so it never lands on the card underneath, and blocks hover so no other
    // card lights up behind it. The wheel goes on through to scroll the page,
    // and fades the menu out first: the card it is fastened to is about to
    // move.
    MouseArea {
        id: tileMenuCatcher
        anchors.fill: parent
        z: 1000
        visible: tileMenu.visible
        hoverEnabled: true
        onPressed: tileMenu.close()
        onWheel: (wheel) => {
            tileMenu.dismissForScroll()
            wheel.accepted = false
        }
    }

    Timer {
        id: releaseScrollPin
        interval: 400
        onTriggered: gameGrid.restoreY = -1
    }

    GameDetails {
        id: detailPopup

        // The launcher gives way as the page opens and comes back as it
        // closes; the page lands on the black (ImpactStage.qml).
        enterDelay: launcherStage.revealAt
        onAboutToShow: launcherStage.engage()
        onAboutToHide: launcherStage.release()

        // A heart toggled on this page rebuilds the grid underneath, so this
        // is the last moment the grids' scroll positions are still intact.
        // Both are captured to match browseDetails below; a grid with nothing
        // pending simply never restores.
        onOpened: {
            gameGrid.restoreY = gameGrid.contentY
            if (root.wishlistView)
                root.wishlistView.restoreY = root.wishlistView.contentY
        }

        onClosed: {
            detailPopup.focusedAction = -1
            gameGrid.restoreY = -1
            if (root.wishlistView)
                root.wishlistView.restoreY = -1
        }
    }

    BrowseDetails {
        id: browseDetails

        onInstallRequested: (appid, name, cover) => installPicker.openFor(appid, name, cover)
        onEpicInstallRequested: (appName, name, cover, thirdParty) =>
                                installPicker.openForEpic(appName, name, cover, thirdParty)

        // Same entrance as detailPopup above.
        enterDelay: launcherStage.revealAt
        onAboutToShow: launcherStage.engage()
        onAboutToHide: launcherStage.release()

        // Favorites, Wishlist and Played open this page now, and a heart or
        // wishlist toggle on it rebuilds the grid underneath -- the same pin
        // detailPopup takes, for the same reason.
        onOpened: {
            gameGrid.restoreY = gameGrid.contentY
            if (root.wishlistView)
                root.wishlistView.restoreY = root.wishlistView.contentY
        }

        onClosed: {
            gameGrid.restoreY = -1
            if (root.wishlistView)
                root.wishlistView.restoreY = -1
        }
    }

    // ── Built on demand ──────────────────────────────────────────────────
    //
    // Settings, the first-run wizard and the install picker are opened now
    // and then, and between them are a few thousand lines of QML that used to
    // live -- objects, bindings and all -- for the whole session. Each is now
    // made when it is opened and let go once it has been closed for
    // kPopupKeepMs, so reopening straight away costs nothing. The ids the rest
    // of the window uses (settingsWindow, firstRunWizard, installPicker) are
    // stand-ins with the same members, which answer sensibly while nothing is
    // loaded.
    readonly property int kPopupKeepMs: 30000

    QtObject {
        id: settingsWindow
        readonly property bool visible: settingsLoader.item ? settingsLoader.item.visible : false
        // -1 is "no preview", which root.cardScale already reads as such.
        readonly property real cardScalePreview:
            settingsLoader.item ? settingsLoader.item.cardScalePreview : -1
        function open() {
            settingsRelease.stop()
            settingsLoader.active = true
            settingsLoader.item.open()
        }
        function close() { if (settingsLoader.item) settingsLoader.item.close() }
        // What the controller hint bar reads.
        readonly property string padLevel: settingsLoader.item ? settingsLoader.item.padLevel : "sidebar"
        readonly property string activeSection: settingsLoader.item ? settingsLoader.item.activeSection : ""
        readonly property bool padMenuOpen: settingsLoader.item ? settingsLoader.item.padMenuOpen : false
        readonly property bool padArmed: settingsLoader.item ? settingsLoader.item.padArmed : false
        // The pad's input while the panel is up; see SettingsWindow.qml.
        function padReset() { if (settingsLoader.item) settingsLoader.item.padReset() }
        function padNavigate(direction) { if (settingsLoader.item) settingsLoader.item.padNavigate(direction) }
        function padAccept() { if (settingsLoader.item) settingsLoader.item.padAccept() }
        function padBack() { return settingsLoader.item ? settingsLoader.item.padBack() : false }
        function padX() { if (settingsLoader.item) settingsLoader.item.padX() }
        function padAdjust(direction) { if (settingsLoader.item) settingsLoader.item.padAdjust(direction) }
        function reportAddResult(added) {
            if (settingsLoader.item) settingsLoader.item.reportAddResult(added)
        }
    }
    Loader {
        id: settingsLoader
        // Filled, since the popup centres itself on its parent.
        anchors.fill: parent
        active: false
        sourceComponent: SettingsWindow {
            onRequestAddDirectory: {
                localFolderDialog.fromSettings = true
                localFolderDialog.open()
            }
            onRequestSteamSignIn: steamLogin.signIn()
            onRequestSteamSignOut: steamLogin.signOut()
            onRequestEpicSignIn: epicLogin.signIn()
            onRequestEpicSignOut: epicLogin.signOut()
            onClosed: settingsRelease.restart()
        }
    }
    Timer {
        id: settingsRelease
        interval: root.kPopupKeepMs
        onTriggered: if (!settingsWindow.visible) settingsLoader.active = false
    }

    // Shown once on a fresh install, when no API keys have been entered yet.
    // Deliberately not blocking anything: the library scan below has already
    // started, and every pane of the wizard can be skipped. Opened from
    // Component.onCompleted rather than at construction so the window is up
    // first and the wizard animates over a populated UI, not a black screen.
    QtObject {
        id: firstRunWizard
        readonly property bool opened: wizardLoader.item ? wizardLoader.item.opened : false
        function open() {
            wizardRelease.stop()
            wizardLoader.active = true
            wizardLoader.item.open()
        }
    }
    Loader {
        id: wizardLoader
        anchors.fill: parent
        active: false
        sourceComponent: FirstRunWizard {
            onClosed: wizardRelease.restart()
        }
    }
    Timer {
        id: wizardRelease
        interval: root.kPopupKeepMs
        onTriggered: if (!firstRunWizard.opened) wizardLoader.active = false
    }

    // The Steam session behind the Library's NOT INSTALLED toggle.
    SteamLogin {
        id: steamLogin
    }

    // The Epic session behind the Epic NOT INSTALLED games and installs.
    EpicLogin {
        id: epicLogin
    }

    // INSTALL on a not-installed card, or on its details page: the drive is
    // picked here and handed to the running Steam, which stays in the tray.
    // Built on demand, like Settings above.
    QtObject {
        id: installPicker
        readonly property bool visibleNow: pickerLoader.item ? pickerLoader.item.visibleNow : false
        function load() {
            pickerRelease.stop()
            pickerLoader.active = true
            return pickerLoader.item
        }
        function openFor(appid, name, cover) { load().openFor(appid, name, cover) }
        function openForEpic(appName, name, cover, thirdParty) {
            load().openForEpic(appName, name, cover, thirdParty)
        }
        function navigate(direction) { if (pickerLoader.item) pickerLoader.item.navigate(direction) }
        function accept() { if (pickerLoader.item) pickerLoader.item.accept() }
        function close() { if (pickerLoader.item) pickerLoader.item.close() }
    }
    Loader {
        id: pickerLoader
        anchors.fill: parent
        active: false
        sourceComponent: InstallPicker {
            onVisibleNowChanged: if (!visibleNow) pickerRelease.restart()
        }
    }
    Timer {
        id: pickerRelease
        interval: root.kPopupKeepMs
        onTriggered: if (!installPicker.visibleNow) pickerLoader.active = false
    }

    // The "Launching <game>" notice, bottom right (LaunchToast.qml).
    LaunchToast {
        id: launchToast
        api: root.api
    }

    // Asks which game a session the tray could not place belonged to
    // (SessionAssignPrompt.qml), bottom left.
    // Only once the library is loaded: answering it records playtime, which
    // the card and the sync should pick up straight away.
    SessionAssignPrompt {
        api: root.api
        suppressed: firstRunWizard.opened || moodOverlay.visible
                    || (root.api ? root.api.isLoading : true)
    }

    // Announces each launch as it begins, whichever control started it: a
    // name new to launchingGames is a launch that just started.
    Connections {
        target: root.api
        property var seenLaunching: []
        function onLaunchStateChanged() {
            const now = root.api.launchingGames
            const seen = []
            for (let i = 0; i < now.length; ++i) {
                if (seenLaunching.indexOf(now[i]) < 0)
                    launchToast.announce(now[i])
                seen.push(now[i])
            }
            seenLaunching = seen
        }
    }

    // Thumbnails the library's covers in the background (see
    // CoverThumbProvider::prewarm), so even the first scroll after a scan reads
    // thumbnails rather than full-size art. Built here, not as a binding, and
    // debounced: a scan changes these lists and the art many times over.
    // The size is the library cover's sourceSize in device pixels, which is
    // what the provider is asked for; owned games not on disk only while the
    // toggle shows them, so nothing is downloaded that is never displayed.
    Timer {
        id: coverPrewarm
        interval: 2000
        onTriggered: {
            if (!root.api || typeof coverThumbs === "undefined" || !coverThumbs)
                return
            const urls = []
            const installed = root.api.gameList || []
            for (let i = 0; i < installed.length; ++i) {
                const game = installed[i]
                const live = game.installDir
                    ? root.api.gameDetailsForInstallDir(game.installDir) : null
                urls.push(live && live.coverPath ? live.coverPath : (game.coverPath || ""))
            }
            if (root.api.showUninstalled) {
                const steam = root.api.ownedSteamGames || []
                for (let i = 0; i < steam.length; ++i)
                    urls.push(root.api.ownedSteamCover(steam[i].appid || 0)
                              || steam[i].coverPath || "")
                const epic = root.api.ownedEpicGames || []
                for (let i = 0; i < epic.length; ++i)
                    urls.push(epic[i].coverPath || "")
            }
            const dpr = Screen.devicePixelRatio
            coverThumbs.prewarm(urls, Math.round(288 * dpr), Math.round(432 * dpr))
        }
    }
    Connections {
        target: root.api
        function onGameListChanged() { coverPrewarm.restart() }
        function onOwnedSteamGamesChanged() { coverPrewarm.restart() }
        function onOwnedEpicGamesChanged() { coverPrewarm.restart() }
        function onArtRevisionChanged() { coverPrewarm.restart() }
        function onShowUninstalledChanged() { coverPrewarm.restart() }
    }

    Component.onCompleted: {
        root.refreshCredentialState()
        if (!root.api.hasCredentials())
            firstRunWizard.open()
        coverPrewarm.restart()
    }

    // Opened from the settings panel's Directories section, which is now the
    // only way in — the top bar's "+ FOLDER" shortcut duplicated it and went.
    // fromSettings is therefore always true today; it stays because it is what
    // routes the result back to the panel, and unpicking it would fork the
    // dialog's one code path for no gain.
    FolderDialog {
        id: localFolderDialog
        title: "Add Local Game Folder"
        property bool fromSettings: false

        onAccepted: {
            const added = root.api.addLocalGameDirectory(String(selectedFolder))
            if (localFolderDialog.fromSettings)
                settingsWindow.reportAddResult(added)
            localFolderDialog.fromSettings = false
        }
        onRejected: localFolderDialog.fromSettings = false
    }

    // ─────────────────────────────────────────────────────────────────────────
    // Main content: filter bar + game grid
    // ─────────────────────────────────────────────────────────────────────────
    // The scrolling view on the page showing, and whether it has left the top.
    // Browse's grid is typed Item over there; it is a GridView or the
    // horizontal rail, and the rail never leaves the top.
    readonly property Item scrollingView:
        root.activeTab === "Recommendations" ? root.recFlick
        : root.activeTab === "Wishlist" ? root.wishlistView
        : root.activeTab === "Browse" ? (root.browseView ? root.browseView.grid : null)
        : gameGrid
    readonly property bool contentScrolled:
        root.scrollingView !== null && !root.scrollingView.atYBeginning

    // ── Controller hints ────────────────────────────────────────────────────
    // What the pad's buttons do on whatever is in front right now, for the
    // strip along the bottom. The top bar's own buttons (LT/RT, LB/RB, LB+X,
    // Y, Start) wear their hints beside them instead, so they are not here.
    function padHint(buttons, label) { return { buttons: buttons, label: label } }

    readonly property var padHints: {
        const h = root.padHint
        if (moodOverlay.visible)
            return [h(["A"], "CHOOSE MOOD")]

        if (settingsWindow.visible) {
            if (settingsWindow.padMenuOpen)
                return [h(["A"], "CHOOSE"), h(["B"], "CLOSE")]
            if (settingsWindow.padLevel !== "page")
                return [h(["A"], "OPEN"), h(["B"], "CLOSE SETTINGS")]
            switch (settingsWindow.activeSection) {
            case "Directories":
                return settingsWindow.padArmed
                    ? [h(["A"], "CONFIRM"), h(["B"], "CANCEL")]
                    : [h(["A"], "SELECT"), h(["X"], "ADD FOLDER"), h(["B"], "BACK")]
            case "Removed games":
                return [h(["A"], "RESTORE"), h(["B"], "BACK")]
            case "UI":
                return [h(["A"], "TOGGLE"), h(["RS"], "CARD SIZE"), h(["B"], "BACK")]
            }
            return [h(["A"], "SELECT"), h(["B"], "BACK")]
        }

        if (installPicker.visibleNow)
            return [h(["A"], "SELECT"), h(["B"], "CANCEL")]
        if (tileMenu.visible)
            return [h(["A"], "SELECT"), h(["B"], "CLOSE")]

        const page = browseDetails.visible ? browseDetails
                   : detailPopup.visible ? detailPopup : null
        if (page) {
            if (page.uninstallArmed)
                return [h(["A"], "CONFIRM"), h(["B"], "CANCEL")]
            if (page.trailerOpen)
                return [h(["A"], "PLAY / PAUSE"), h(["B"], "CLOSE")]
            if (page.lightboxOpen)
                return [h(["A"], "NEXT"), h(["B"], "CLOSE")]
            const items = []
            switch (page.padZone) {
            case "actions":     items.push(h(["A"], "SELECT")); break
            case "about":       if (page.hasStoryline) items.push(h(["A"], "STORYLINE")); break
            case "trailers":    items.push(h(["A"], "PLAY TRAILER")); break
            case "screenshots": items.push(h(["A"], "VIEW")); break
            case "reviews":     items.push(h(["A"], "READ MORE")); break
            }
            if (page.hasFolder)
                items.push(h(["LB", "Y"], "OPEN FOLDER"))
            items.push(h(["RS"], "SCROLL"))
            items.push(h(["B"], "CLOSE"))
            return items
        }

        const gameTab = root.activeTab === "Library" || root.activeTab === "Favorites"
                        || root.activeTab === "Played"
        const items = [h(["A"], "DETAILS")]
        if (gameTab) {
            items.push(h(["X"], "PLAY"))
            items.push(h(["RS"], "MENU"))
        }
        const editing = librarySearch.editing
                        || (root.activeTab === "Browse" && !!root.browseView && root.browseView.searchEditing)
        if (editing)
            items.push(h(["B"], "LEAVE SEARCH"))
        else if (root.activeTab !== "Library")
            items.push(h(["B"], "LIBRARY"))
        return items
    }

    // Over every page and panel, popups included, so it is the one place
    // the hints live wherever the pad is.
    PadHintBar {
        parent: Overlay.overlay
        z: 100000
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 12 }
        hints: root.padHints
        // Not over a trailer playing full screen.
        shown: root.padHintsShown
               && !(detailPopup.visible && detailPopup.trailerFullscreen)
               && !(browseDetails.visible && browseDetails.trailerFullscreen)
    }

    // Everything that makes up the launcher, in one item so a details page
    // can push it in, blur it and dip it to black as it opens. The pages and
    // the mood picker stay outside: they are what the launcher gives way to.
    ImpactStage {
        id: launcherStage
        anchors.fill: parent

        // Where the cards' hover glows are drawn (see CoverGlow.qml). Behind the
        // content and outside every grid, so a glow is never cut off by a grid's
        // clip and sits under the neighbouring cards rather than over them.
        Item {
            id: glowStage
            anchors.fill: parent
        }

        // ── Header backdrop ─────────────────────────────────────────────────────
        //
        // Window-coloured cover over the tab bar and everything above it, between
        // the glows and the content. Clear at the top of the page, so the top
        // row's glow rises softly behind the tabs. Once scrolled, the lit card can
        // be half under the view's top edge with its whole glow spilling up into
        // the header -- too strong there -- so the bar goes opaque.
        //
        // Down to the bar's bottom, not the scrolling view's top: covering the gap
        // between them as well cut the glow off well short of the tabs.
        Rectangle {
            anchors { left: parent.left; right: parent.right; top: parent.top }
            height: {
                root.width; root.height; navBar.y; navBar.height   // dependencies
                return navBar.mapToItem(null, 0, navBar.height).y
            }
            color: Theme.bgWindow
            visible: opacity > 0
            opacity: root.contentScrolled ? 1.0 : 0.0
            Behavior on opacity { NumberAnimation { duration: 200 } }

            // A few pixels of fade below the bar, so the glow stops in a soft
            // edge rather than a ruled line.
            Rectangle {
                anchors { left: parent.left; right: parent.right; top: parent.bottom }
                height: 8
                gradient: Gradient {
                    GradientStop { position: 0.0; color: Theme.bgWindow }
                    GradientStop { position: 1.0; color: "transparent" }
                }
            }
        }

        ColumnLayout {
            id: pageContent
            anchors.fill: parent
            anchors.margins: 40
            // Down to the window's edge, so cards scroll out of it rather than
            // being cut off 40 px short. Each page's scrolling view puts the 40
            // back as its own bottomMargin, so the last row still clears it.
            anchors.bottomMargin: 0
            spacing: 30

            // Top navigation + library filters
            Rectangle {
                id: navBar
                Layout.fillWidth: true
                Layout.preferredHeight: 35
                // Clear, so a top-row card's glow shows through behind the tabs
                // instead of stopping at a hard line along the bar.
                color: "transparent"
                z: 10

                RowLayout {
                    anchors.fill: parent
                    spacing: 15

                Row {
                    spacing: 10
                    Layout.alignment: Qt.AlignLeft

                    Repeater {
                        model: ["Library", "Recommendations", "Browse", "Favorites", "Wishlist", "Played"]
                        delegate: Rectangle {
                            id: tabButton
                            required property string modelData
                            required property int index

                            // LT and RT step through the tabs: their hints
                            // sit either side of the row, outside the layout.
                            PadGlyph {
                                visible: tabButton.index === 0 && root.padHintsShown
                                anchors { right: parent.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                                button: "LT"
                                size: 22
                            }
                            PadGlyph {
                                visible: tabButton.index === root.tabs.length - 1 && root.padHintsShown
                                anchors { left: parent.right; leftMargin: 8; verticalCenter: parent.verticalCenter }
                                button: "RT"
                                size: 22
                            }

                            readonly property bool active: root.activeTab === tabButton.modelData
                            // Hover stops short of the active look, so the two stay
                            // tellable apart when the mouse is sitting on a tab.
                            readonly property bool hovered:
                                tabArea.containsMouse && root.mouseInControl && !tabButton.active

                            // Derived from the label rather than a per-tab special
                            // case, so adding a tab needs no width bookkeeping.
                            width: tabLabel.implicitWidth + 44
                            height: 35
                            radius: 17
                            color: tabButton.active ? Theme.accent : (tabButton.hovered ? Theme.bgEmphasis : Theme.bgRaised)
                            border.color: tabButton.hovered ? Theme.borderStrong : Theme.borderControl

                            Behavior on color { ColorAnimation { duration: 150 } }

                            Text {
                                id: tabLabel
                                anchors.centerIn: parent
                                text: tabButton.modelData.toUpperCase()
                                font.pixelSize: 12; font.bold: true; font.letterSpacing: 1
                                color: tabButton.active ? Theme.textInverse : (tabButton.hovered ? Theme.textBody : Theme.textMuted)
                            }

                            MouseArea {
                                id: tabArea
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    root.activeTab = tabButton.modelData
                                    // No reload here — see cycleTab().
                                    if (tabButton.modelData === "Recommendations")
                                        root.recFocus = "library"
                                }
                            }
                        }
                    }
                }

                Item {
                    Layout.fillWidth: true
                }

                // Search within the tab -- not on Recommendations, which is a ranked
                // list rather than a collection to look things up in. Bound both
                // ways through root.searchText so a tab switch clears the box.
                SearchField {
                    id: librarySearch
                    Layout.alignment: Qt.AlignVCenter
                    visible: root.searchable
                    padButton: "Y"
                    padShown: root.padConnected
                    placeholderText: root.activeTab === "Library"
                                     ? "Search installed games"
                                     : "Search " + root.activeTab.toLowerCase()
                    text: root.searchText
                    onTextChanged: {
                        // Equal when the change came down the binding (a tab
                        // switch clearing it, which stamps for itself) rather
                        // than from the keyboard.
                        if (librarySearch.text === root.searchText)
                            return
                        // Stamped first, so it is set before the grids rebuild.
                        root.popStamp = Date.now()
                        root.searchText = librarySearch.text
                    }
                }

                Shortcut {
                    sequence: "Ctrl+F"
                    enabled: (root.searchable || root.activeTab === "Browse")
                             && !detailPopup.visible && !browseDetails.visible
                             && !moodOverlay.visible
                    onActivated: root.activeTab === "Browse"
                                 ? (root.browseView && root.browseView.focusSearch())
                                 : librarySearch.focusField()
                }

                // Sits after the search field rather than beside the tabs.
                // Only one of these three is ever visible at once — filters on
                // Library, reset on Favorites, refresh on Recommendations — so
                // they share the same slot on the right.
                Row {
                    spacing: 15
                    Layout.alignment: Qt.AlignVCenter
                    visible: root.activeTab === "Library"

                    // ALL / STEAM / OTHERS as a dropdown: the pill names the
                    // current filter, the menu below it picks another.
                    Rectangle {
                        id: filterButton

                        // The "Local" filter keeps its id (it matches game.source)
                        // but reads as "Others" on screen.
                        function labelFor(f) { return (f === "Local" ? "Others" : f).toUpperCase() }

                        readonly property bool hovered:
                            filterArea.containsMouse && root.mouseInControl
                        readonly property bool lit: filterButton.hovered || filterMenu.shown

                        width: filterButtonRow.implicitWidth + 40
                        height: 35; radius: 17
                        color: filterButton.lit ? Theme.bgEmphasis : Theme.bgRaised
                        border.color: filterButton.lit ? Theme.borderStrong : Theme.borderControl

                        Behavior on color { ColorAnimation { duration: 150 } }

                        Row {
                            id: filterButtonRow
                            anchors.centerIn: parent
                            spacing: 10

                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: filterButton.labelFor(root.activeFilter)
                                font.pixelSize: 12; font.bold: true; font.letterSpacing: 1
                                color: Theme.textBody
                            }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: String.fromCharCode(0xE70D)   // chevron down
                                font.family: Qt.fontFamilies().indexOf("Segoe Fluent Icons") >= 0
                                             ? "Segoe Fluent Icons" : "Segoe MDL2 Assets"
                                font.pixelSize: 9
                                color: filterButton.lit ? Theme.textPrimary : Theme.textMuted
                                rotation: filterMenu.shown ? 180 : 0
                                Behavior on color { ColorAnimation { duration: 150 } }
                                Behavior on rotation { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
                            }
                        }

                        MouseArea {
                            id: filterArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: filterMenu.open()
                        }

                        // Under the pill, in the gap above the grid, so the
                        // bar's layout does not move when the pad takes over.
                        PadHint {
                            visible: root.padHintsShown
                            anchors { top: parent.bottom; topMargin: 6; horizontalCenter: parent.horizontalCenter }
                            buttons: ["LB", "RB"]
                            joiner: "/"
                            size: 18
                        }

                        Popup {
                            id: filterMenu
                            // True from the moment it starts opening until it starts
                            // closing, so the chevron turns with the menu, not after.
                            property bool shown: false
                            onAboutToShow: filterMenu.shown = true
                            onAboutToHide: filterMenu.shown = false

                            x: 0
                            y: filterButton.height + 6
                            width: Math.max(filterButton.width, 160)
                            padding: 6
                            transformOrigin: Popup.TopLeft

                            // Modal so the click that closes it is consumed -- a press
                            // on the pill then shuts the menu instead of reopening it.
                            modal: true
                            dim: false
                            closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

                            enter: Transition {
                                ParallelAnimation {
                                    NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 160; easing.type: Easing.OutCubic }
                                    NumberAnimation { property: "scale"; from: 0.94; to: 1; duration: 160; easing.type: Easing.OutCubic }
                                }
                            }
                            exit: Transition {
                                ParallelAnimation {
                                    NumberAnimation { property: "opacity"; to: 0; duration: 110; easing.type: Easing.InCubic }
                                    NumberAnimation { property: "scale"; to: 0.97; duration: 110; easing.type: Easing.InCubic }
                                }
                            }

                            background: Rectangle {
                                color: Theme.bgSurface
                                radius: 10
                                border.color: Theme.borderControl
                                border.width: 1
                            }

                            contentItem: Column {
                                Repeater {
                                    model: root.filters
                                    delegate: Rectangle {
                                        id: filterRow
                                        required property string modelData
                                        readonly property bool active: root.activeFilter === filterRow.modelData

                                        width: filterMenu.availableWidth
                                        height: 36
                                        radius: 6
                                        color: filterRowArea.containsMouse ? Theme.bgActive : "transparent"
                                        Behavior on color { ColorAnimation { duration: 120 } }

                                        Text {
                                            anchors { left: parent.left; leftMargin: 12; verticalCenter: parent.verticalCenter }
                                            text: filterButton.labelFor(filterRow.modelData)
                                            font.pixelSize: 12; font.bold: true; font.letterSpacing: 1
                                            color: filterRow.active ? Theme.accent
                                                 : (filterRowArea.containsMouse ? Theme.textPrimary : Theme.textMuted)
                                        }
                                        Text {
                                            anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                                            visible: filterRow.active
                                            text: String.fromCharCode(0xE73E)   // checkmark
                                            font.family: Qt.fontFamilies().indexOf("Segoe Fluent Icons") >= 0
                                                         ? "Segoe Fluent Icons" : "Segoe MDL2 Assets"
                                            font.pixelSize: 12
                                            color: Theme.accent
                                        }

                                        MouseArea {
                                            id: filterRowArea
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                root.activeFilter = filterRow.modelData
                                                filterMenu.close()
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // Adds the Steam games you own but have not installed,
                    // after the installed ones. Not a filter -- it combines with
                    // ALL and STEAM -- so it reads as a switch rather than a
                    // fourth choice. Nothing it adds is an OTHERS game.
                    Rectangle {
                        id: notInstalledToggle
                        readonly property bool on: !!root.api && root.api.showUninstalled
                        readonly property bool hovered:
                            notInstalledArea.containsMouse && root.mouseInControl

                        visible: root.filterHasStores
                        width: notInstalledRow.implicitWidth + 40
                        height: 35; radius: 17
                        color: notInstalledToggle.on ? Theme.steamBg
                             : (notInstalledToggle.hovered ? Theme.bgEmphasis : Theme.bgRaised)
                        border.color: notInstalledToggle.on ? Theme.steamAccent
                                    : (notInstalledToggle.hovered ? Theme.borderStrong : Theme.borderControl)
                        Behavior on color { ColorAnimation { duration: 150 } }

                        Row {
                            id: notInstalledRow
                            anchors.centerIn: parent
                            spacing: 8

                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: "NOT INSTALLED"
                                font.pixelSize: 12; font.bold: true; font.letterSpacing: 1
                                color: notInstalledToggle.on ? Theme.steamAccent
                                     : (notInstalledToggle.hovered ? Theme.textBody : Theme.textMuted)
                            }
                        }

                        MouseArea {
                            id: notInstalledArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.api.setShowUninstalled(!notInstalledToggle.on)
                        }

                        PadHint {
                            visible: root.padHintsShown
                            anchors { top: parent.bottom; topMargin: 6; horizontalCenter: parent.horizontalCenter }
                            buttons: ["LB", "X"]
                            size: 18
                        }
                    }
                }

                // Reset likes — empties the taste profile the recommender ranks
                // from, for a clean start. Not undoable, so it arms first rather
                // than firing on one click, the same two-step the folder removal in
                // SettingsWindow uses. Hidden with nothing to clear.
                Row {
                    id: resetLikesRow
                    spacing: 8
                    readonly property bool hasFavorites:
                        root.api && root.api.favoriteGames && root.api.favoriteGames.length > 0

                    visible: root.activeTab === "Favorites" && resetLikesRow.hasFavorites
                    // Covers both leaving the tab and clearing the last favourite,
                    // so the confirm step is never left armed for a later visit.
                    onVisibleChanged: if (!resetLikesRow.visible) root.resetLikesArmed = false

                    Rectangle {
                        id: resetLikesButton
                        readonly property bool hovered: resetLikesArea.containsMouse && root.mouseInControl

                        width: 150; height: 35; radius: 17
                        visible: !root.resetLikesArmed
                        color: resetLikesButton.hovered ? Theme.accent : Theme.bgRaised
                        border.color: resetLikesButton.hovered ? Theme.focusRing : Theme.borderControl

                        Behavior on color { ColorAnimation { duration: 150 } }

                        Text {
                            anchors.centerIn: parent
                            text: "RESET LIKES"
                            font.pixelSize: 12; font.bold: true; font.letterSpacing: 1
                            color: resetLikesButton.hovered ? Theme.textInverse : Theme.textMuted
                        }

                        MouseArea {
                            id: resetLikesArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.resetLikesArmed = true
                        }
                    }

                    Rectangle {
                        id: confirmResetButton
                        width: 170; height: 35; radius: 17
                        visible: root.resetLikesArmed
                        color: confirmResetArea.containsMouse ? Theme.danger : Theme.dangerRest

                        Text {
                            anchors.centerIn: parent
                            text: "CLEAR ALL LIKES"
                            color: Theme.textPrimary; font.pixelSize: 12; font.bold: true; font.letterSpacing: 1
                        }

                        MouseArea {
                            id: confirmResetArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                root.resetLikesArmed = false
                                if (root.api)
                                    root.api.resetPreferences()
                            }
                        }
                    }

                    Rectangle {
                        id: cancelResetButton
                        width: 100; height: 35; radius: 17
                        visible: root.resetLikesArmed
                        color: cancelResetArea.containsMouse ? Theme.bgEmphasis : "transparent"
                        border.color: Theme.borderControl; border.width: 1

                        Text {
                            anchors.centerIn: parent
                            text: "CANCEL"
                            color: Theme.textSecondary; font.pixelSize: 12; font.bold: true; font.letterSpacing: 1
                        }

                        MouseArea {
                            id: cancelResetArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.resetLikesArmed = false
                        }
                    }
                }

                // Settings — full directory management lives here.
                Rectangle {
                    id: settingsButton
                    readonly property bool hovered: settingsArea.containsMouse && root.mouseInControl

                    implicitWidth: 35; implicitHeight: 35; radius: 17
                    // Not the accent fill on hover: the accent is white, and so is the icon.
                    color: settingsButton.hovered ? Theme.bgEmphasis : Theme.bgRaised
                    border.color: settingsButton.hovered ? Theme.focusRing : Theme.borderControl

                    onHoveredChanged: if (hovered && !settingsIcon.running) settingsIcon.restart()

                    // 180 frames at 60 fps, 56 px cells on a 15x12 sheet (2x for HiDPI).
                    // One full roll per hover; it finishes even if the pointer leaves.
                    AnimatedSprite {
                        id: settingsIcon
                        anchors.centerIn: parent
                        width: 28; height: 28
                        source: "assets/settings_roll.png"
                        frameWidth: 56; frameHeight: 56
                        frameCount: 180
                        frameRate: 60
                        loops: 1
                        running: false
                        interpolate: false
                        smooth: true
                    }

                    MouseArea {
                        id: settingsArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: settingsWindow.open()
                    }

                    PadGlyph {
                        visible: root.padHintsShown
                        anchors { top: parent.bottom; topMargin: 6; horizontalCenter: parent.horizontalCenter }
                        button: "Start"
                        size: 20
                    }
                }

                Rectangle {
                    id: refreshButton
                    readonly property bool hovered: refreshRecommendationArea.containsMouse && root.mouseInControl

                    // From the click until the run it asked for has finished.
                    // Set on click rather than read off isRecommendationLoading:
                    // loadRecommendations() debounces for 1.2 s before the run
                    // starts, and a click during a run already going is queued
                    // behind it. So the spinner stays until a run that *started*
                    // after the click ends -- not the one that was in flight.
                    property bool busy: false
                    property bool runStarted: false

                    // Busy, the capsule draws in to a circle round the spinner.
                    // It is a direct child of the nav bar's RowLayout, which
                    // re-lays out on every step of the width animation; the
                    // spacer before these buttons pins them to the right edge,
                    // so the settings button glides right with the shrinking
                    // edge and back out again, with no animation of its own.
                    readonly property real fullWidth: 120
                    readonly property real circleWidth: 35
                    implicitWidth: refreshButton.busy ? refreshButton.circleWidth : refreshButton.fullWidth
                    implicitHeight: 35; radius: height / 2
                    visible: root.activeTab === "Recommendations"
                    color: (refreshButton.busy || refreshButton.hovered) ? Theme.accent : Theme.bgRaised
                    border.color: (refreshButton.busy || refreshButton.hovered) ? Theme.focusRing : Theme.borderControl

                    Behavior on implicitWidth { NumberAnimation { duration: 380; easing.type: Easing.InOutCubic } }
                    Behavior on color { ColorAnimation { duration: 150 } }
                    Behavior on border.color { ColorAnimation { duration: 150 } }

                    Connections {
                        target: root.api
                        enabled: refreshButton.busy
                        function onRecommendationLoadingChanged() {
                            if (root.api.isRecommendationLoading)
                                refreshButton.runStarted = true
                            else if (refreshButton.runStarted)
                                refreshButton.busy = false
                        }
                    }

                    // The label leaves at once, before the edges reach it, and
                    // only returns once the capsule has grown back round it.
                    // With a pad connected, Y (which presses it) leads the label,
                    // as it marks the search box on the other tabs.
                    Row {
                        anchors.centerIn: parent
                        spacing: 8
                        opacity: !refreshButton.busy && refreshButton.width > refreshButton.fullWidth - 8 ? 1 : 0
                        visible: opacity > 0
                        Behavior on opacity { NumberAnimation { duration: 120 } }

                        PadGlyph {
                            anchors.verticalCenter: parent.verticalCenter
                            visible: root.padConnected
                            button: "Y"
                            size: 20
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "REFRESH"
                            font.pixelSize: 12; font.bold: true; font.letterSpacing: 1
                            color: refreshButton.hovered ? Theme.textInverse : Theme.textMuted
                        }
                    }

                    // Fades in as the circle closes and out before it opens.
                    // The SVG's circle spans half its box, so 30 px gives a
                    // 15 px ring; the stroke is a touch bolder than the
                    // original's 50 to read at that size.
                    Swirling {
                        anchors.centerIn: parent
                        width: 30; height: 30
                        opacity: refreshButton.busy && refreshButton.width < refreshButton.circleWidth + 12 ? 1 : 0
                        visible: opacity > 0
                        running: visible
                        color: Theme.textInverse
                        strokeWidth: 64
                        Behavior on opacity { NumberAnimation { duration: 160 } }
                    }

                    MouseArea {
                        id: refreshRecommendationArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: refreshButton.busy ? Qt.BusyCursor : Qt.PointingHandCursor
                        onClicked: refreshButton.refresh()
                    }

                    // The click, and the pad's Y on this tab.
                    function refresh() {
                        if (!root.api || refreshButton.busy) return
                        refreshButton.runStarted = false
                        refreshButton.busy = true
                        root.api.loadRecommendations()
                    }
                }
                }

                // ─────────────────────────────────────────────────────────────
                // Scan progress
                //
                // This replaced a full-screen 90%-opaque modal overlay. On a
                // machine with cold caches that overlay sat there for as long as
                // it took to resolve every title and download every cover, with an
                // indeterminate spinner and no way to touch anything — the app
                // looked hung. The scan now publishes titles before it starts
                // fetching, so the only thing still needed is a quiet indication
                // that work is ongoing.
                //
                // Deliberately small and out of the content: it reports, it does
                // not interrupt. It disappears the instant scanActive goes false.
                //
                // Hung in the gap under the bar rather than placed in the row:
                // as a row item its ~380 px pushed the filter and settings
                // buttons off the right edge of the window for as long as it
                // showed.
                // ─────────────────────────────────────────────────────────────
                Row {
                    id: scanStrip
                    anchors { top: parent.bottom; topMargin: 8; right: parent.right }
                    spacing: 10
                    visible: root.api ? root.api.scanActive : false

                    readonly property int done:  root.api ? root.api.scanDone  : 0
                    readonly property int total: root.api ? root.api.scanTotal : 0

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: root.api ? root.api.scanPhase : ""
                        color: Theme.textMuted
                        font.pixelSize: 11
                        font.bold: true
                        font.letterSpacing: 1
                    }

                    // The count beside it carries the progress; the bar only says
                    // "still working".
                    LoadingBar {
                        anchors.verticalCenter: parent.verticalCenter
                        running: scanStrip.visible
                    }

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: scanStrip.total > 0
                        text: scanStrip.done + " / " + scanStrip.total
                        color: Theme.textFaint
                        font.pixelSize: 11
                    }
                }
            }

            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                // Library, Favorites and Played share page 0 — same cards,
                // different model.
                currentIndex: root.activeTab === "Recommendations" ? 1
                            : root.activeTab === "Wishlist" ? 2
                            : root.activeTab === "Browse" ? 3 : 0

                // Game grid
                GridView {
                    id: gameGrid
                    clip: true
                    // Elastic gutters. A GridView fits floor(width/cellWidth)
                    // columns and abandons the remainder at the right edge -- a
                    // whole card's width of dead space at some sizes. Taking the
                    // count from a minimum and dividing the width back out spends
                    // the remainder on the gutters instead, and the card itself
                    // never changes size.
                    //
                    // The minimum only decides how many columns fit. It is 280
                    // scaled with the card (root.cardMinCellWidth), so the gutters
                    // keep their proportion at every card size.
                    readonly property int minCellWidth: root.cardMinCellWidth
                    readonly property int columns:
                        Math.max(1, Math.floor(gameGrid.width / gameGrid.minCellWidth))

                    cellWidth: gameGrid.width > 0
                               ? Math.floor(gameGrid.width / gameGrid.columns)
                               : gameGrid.minCellWidth
                    cellHeight: root.cardCoverHeight + (root.coverOnlyCards ? 34 : 80)
                    // pageContent's bottom margin, moved inside the scroll range.
                    bottomMargin: 40

                    // Two rows built ahead of the viewport each way, and cards that
                    // leave it are pooled and handed the next row instead of being
                    // destroyed. Without either, a fast fling built every card --
                    // forty-odd objects and a library lookup each -- in the frame
                    // its row came into view, which is the stutter. The buffer is
                    // incubated across frames; see the delegate's onPooled /
                    // onReused for what a recycled card has to reset.
                    cacheBuffer: gameGrid.cellHeight * 2
                    reuseItems: true

                    ScrollBar.vertical: VortexScrollBar { }
                    WheelScroller { view: gameGrid }

                    // No current item until the pad asks for one. A model reload
                    // (first scan, filter change) puts it back to -1 for the mouse,
                    // and back onto the first card once the pad is in use.
                    currentIndex: -1

                    // Why the NOT INSTALLED games are missing or stale, with the
                    // sign-in that fixes it. Library only, and only while the
                    // toggle is on -- the bridge has a status line otherwise too.
                    header: Column {
                        id: libraryNotes
                        width: gameGrid.width
                        readonly property bool showing:
                            !!root.api && root.api.showUninstalled && root.activeTab === "Library"
                            && root.filterHasStores

                    Item {
                        id: steamNote
                        readonly property string status:
                            (libraryNotes.showing && root.activeFilter !== "Epic")
                                ? (root.api.steamOwnedStatus || "") : ""
                        width: gameGrid.width
                        height: status !== "" ? 64 : 0
                        visible: status !== ""

                        Rectangle {
                            anchors.centerIn: parent
                            width: Math.min(parent.width - 32, steamNoteRow.implicitWidth + 40)
                            height: 46; radius: 10
                            color: Theme.steamBg
                            border.color: Theme.steamBgPressed

                            Row {
                                id: steamNoteRow
                                anchors.centerIn: parent
                                spacing: 16

                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: steamNote.status
                                    color: Theme.textBody
                                    font.pixelSize: 13
                                }

                                Rectangle {
                                    id: steamSignInButton
                                    visible: !!root.api && !root.api.steamSignedIn
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: steamSignInLabel.implicitWidth + 28
                                    height: 30; radius: 15
                                    color: steamSignInArea.containsMouse ? Theme.steamAccent : Theme.steamBgPressed
                                    border.color: Theme.steamAccent
                                    Behavior on color { ColorAnimation { duration: 120 } }

                                    Text {
                                        id: steamSignInLabel
                                        anchors.centerIn: parent
                                        text: "SIGN IN TO STEAM"
                                        color: steamSignInArea.containsMouse ? Theme.steamBg : Theme.steamAccent
                                        font.pixelSize: 11; font.bold: true; font.letterSpacing: 1
                                    }
                                    MouseArea {
                                        id: steamSignInArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: steamLogin.signIn()
                                    }
                                }
                            }
                        }
                    }

                    // Epic's counterpart: why the owned Epic games are missing,
                    // with the sign-in, and the offer to take over games the
                    // Epic Games Launcher installed.
                    Item {
                        id: epicNote
                        readonly property string status:
                            (libraryNotes.showing && root.activeFilter !== "Steam")
                                ? (root.api.epicOwnedStatus || "") : ""
                        width: gameGrid.width
                        height: status !== "" ? 64 : 0
                        visible: status !== ""

                        Rectangle {
                            anchors.centerIn: parent
                            width: Math.min(parent.width - 32, epicNoteRow.implicitWidth + 40)
                            height: 46; radius: 10
                            color: Theme.epicBg
                            border.color: Theme.epicBgPressed

                            Row {
                                id: epicNoteRow
                                anchors.centerIn: parent
                                spacing: 16

                                Image {
                                    anchors.verticalCenter: parent.verticalCenter
                                    source: "assets/epic.png"
                                    sourceSize.width: 20; sourceSize.height: 20
                                    width: 20; height: 20
                                }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: epicNote.status
                                    color: Theme.textBody
                                    font.pixelSize: 13
                                }

                                Rectangle {
                                    visible: !!root.api && !root.api.epicSignedIn && root.api.legendaryAvailable
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: epicSignInLabel.implicitWidth + 28
                                    height: 30; radius: 15
                                    color: epicSignInArea.containsMouse ? Theme.epicAccent : Theme.epicBgPressed
                                    border.color: Theme.epicAccent
                                    Behavior on color { ColorAnimation { duration: 120 } }

                                    Text {
                                        id: epicSignInLabel
                                        anchors.centerIn: parent
                                        text: "SIGN IN TO EPIC"
                                        color: epicSignInArea.containsMouse ? Theme.epicBg : Theme.epicAccent
                                        font.pixelSize: 11; font.bold: true; font.letterSpacing: 1
                                    }
                                    MouseArea {
                                        id: epicSignInArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: epicLogin.signIn()
                                    }
                                }
                            }
                        }
                    }

                    // Signed in, with games the Epic Games Launcher installed:
                    // one click hands them to Legendary, so they update and
                    // uninstall from here too.
                    Item {
                        id: epicImportNote
                        readonly property int count:
                            (root.api && root.activeTab === "Library"
                             && (root.activeFilter === "Epic" || root.activeFilter === "All")
                             && root.api.epicSignedIn)
                                ? (root.api.epicImportable || []).length : 0
                        width: gameGrid.width
                        height: count > 0 ? 64 : 0
                        visible: count > 0

                        Rectangle {
                            anchors.centerIn: parent
                            width: Math.min(parent.width - 32, epicImportRow.implicitWidth + 40)
                            height: 46; radius: 10
                            color: Theme.epicBg
                            border.color: Theme.epicBgPressed

                            Row {
                                id: epicImportRow
                                anchors.centerIn: parent
                                spacing: 16

                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: epicImportNote.count === 1
                                          ? "1 game from the Epic Games Launcher can be managed by Vortex"
                                          : epicImportNote.count + " games from the Epic Games Launcher can be managed by Vortex"
                                    color: Theme.textBody
                                    font.pixelSize: 13
                                }
                                Rectangle {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: epicImportLabel.implicitWidth + 28
                                    height: 30; radius: 15
                                    color: epicImportArea.containsMouse ? Theme.epicAccent : Theme.epicBgPressed
                                    border.color: Theme.epicAccent
                                    Text {
                                        id: epicImportLabel
                                        anchors.centerIn: parent
                                        text: "LET VORTEX MANAGE THEM"
                                        color: epicImportArea.containsMouse ? Theme.epicBg : Theme.epicAccent
                                        font.pixelSize: 11; font.bold: true; font.letterSpacing: 1
                                    }
                                    MouseArea {
                                        id: epicImportArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            root.api.logEpic("EpicImport", "LET VORTEX MANAGE THEM pressed")
                                            root.api.importEpicLauncherGames()
                                        }
                                    }
                                }
                            }
                        }
                    }
                    }

                    Text {
                        anchors.centerIn: parent
                        visible: gameGrid.count === 0 && root.searchText.trim() !== ""
                        text: "NO MATCHES FOR \u201C" + root.searchText.trim() + "\u201D"
                        width: gameGrid.width - 80
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideMiddle
                        color: Theme.textGhost
                        font.pixelSize: 16
                        font.bold: true
                        font.letterSpacing: 2
                    }

                    Text {
                        anchors.centerIn: parent
                        visible: gameGrid.count === 0 && root.activeTab === "Favorites"
                                 && root.searchText.trim() === ""
                        text: "NO FAVORITES YET\nOpen a game and tap the heart"
                        horizontalAlignment: Text.AlignHCenter
                        color: Theme.textGhost
                        font.pixelSize: 16
                        font.bold: true
                        font.letterSpacing: 2
                    }

                    Text {
                        anchors.centerIn: parent
                        visible: gameGrid.count === 0 && root.activeTab === "Played"
                                 && root.searchText.trim() === ""
                        text: "NOTHING PLAYED YET\nLaunch a game and it lands here for good"
                        horizontalAlignment: Text.AlignHCenter
                        color: Theme.textGhost
                        font.pixelSize: 16
                        font.bold: true
                        font.letterSpacing: 2
                    }

                    // Where to put the grid back after the details page changes
                    // a list it is showing.
                    //
                    // Favorites and Played are derived lists: a heart moving
                    // rebuilds them, GridView is handed a new JS array and answers
                    // by dropping the scroll position. The Library escapes this
                    // because the bridge patches gameList in place (see
                    // updatePreference), which a derived list cannot do.
                    //
                    // Captured when the details page opens rather than when the
                    // change lands -- by then the old position is already gone --
                    // and re-asserted rather than applied once, because
                    // contentHeight is not final when countChanged fires. Safe to
                    // re-assert: the page is modal, so nothing can scroll the grid
                    // while a value is pending. -1 means nothing is.
                    property real restoreY: -1

                    function restoreScroll() {
                        if (gameGrid.restoreY < 0)
                            return
                        gameGrid.contentY = Math.max(0, Math.min(
                            gameGrid.restoreY,
                            gameGrid.contentHeight + gameGrid.bottomMargin - gameGrid.height))
                    }

                    onContentHeightChanged: gameGrid.restoreScroll()

                    onCountChanged: {
                        gameGrid.restoreScroll()

                        if (!root.padActive || gameGrid.count === 0)
                            gameGrid.currentIndex = -1
                        else if (gameGrid.currentIndex < 0)
                            gameGrid.currentIndex = 0
                    }

                    // Favorites is the library grid with a different model rather
                    // than a second copy of the card markup.
                    model: {
                        if (!root.api) return [];
                        let list;
                        if (root.activeTab === "Favorites")
                            list = root.api.favoriteGames || [];
                        // Everything ever played, installed or not. Comes from the
                        // bridge already ordered and de-duplicated -- see
                        // VortexBridge::playedGames().
                        else if (root.activeTab === "Played")
                            list = root.api.playedGames || [];
                        else if (!root.api.gameList)
                            list = [];
                        else {
                            // NOT INSTALLED appends the owned Steam games that are
                            // not on the disk. Never on OTHERS: all of them are
                            // Steam games.
                            const all = (root.api.showUninstalled && root.filterHasStores)
                                ? root.api.gameList.concat(root.api.ownedSteamGames || [],
                                                           root.api.ownedEpicGames || [])
                                : root.api.gameList;
                            list = root.activeFilter === "All" ? all
                                : all.filter(function(game) {
                                    return game.source === root.activeFilter;
                                });
                        }

                        if (root.searchText.trim() === "")
                            return list;
                        // The live title as well as the snapshot's: pass 2 renames
                        // a local game in place without republishing the list, so
                        // the card can show a name modelData never had (see
                        // liveDetails below).
                        return list.filter(function(game) {
                            const live = game.installDir
                                ? root.api.gameDetailsForInstallDir(game.installDir) : null;
                            return root.matchesSearch([game.name, live ? live.name : ""]);
                        });
                    }

                    delegate: Item {
                        id: gameDelegate
                        required property var modelData
                        required property int index

                        // Mouse hover and controller focus light the card the same
                        // way, but only whichever input is currently driving.
                        //
                        // The overflow button and the play button both count as
                        // being on the card. They sit above cardArea and take the
                        // hover off it, and since both only show while the card is
                        // lit, leaving either out made the two chase each other:
                        // hover the button, the card unlights, the button vanishes,
                        // the card lights again.
                        readonly property bool mouseOver:
                            (cardArea.containsMouse || overflowArea.containsMouse
                             || playArea.containsMouse || installArea.containsMouse
                             || cancelArea.containsMouse || pauseArea.containsMouse)
                            && root.mouseInControl
                        readonly property bool highlighted:
                            gameDelegate.mouseOver
                            || (gameDelegate.GridView.isCurrentItem && root.padInControl)

                        // The pointer is in the control row along the foot of the
                        // cover -- PLAY or INSTALL, the dots, pause and cancel --
                        // or the gap just under it. 64 is the tallest of those
                        // (the 44px download buttons) plus their 10px margin and
                        // 10px of slack above. The buttons' own MouseAreas take
                        // the hover off cardArea already; this clears the space
                        // around them too.
                        readonly property bool overControlRow: {
                            if (!cardArea.containsMouse) return false
                            const p = capsuleContainer.mapFromItem(cardArea, cardArea.mouseX, cardArea.mouseY)
                            return p.x >= 0 && p.x <= capsuleContainer.width
                                && p.y >= capsuleContainer.height - 64
                                && p.y <= capsuleContainer.height + 12
                        }

                        // The title under the pointer (cursorTitle): mouse only,
                        // not around the card's controls, and not while its menu
                        // is open over it.
                        readonly property bool showsCursorTitle:
                            cardArea.containsMouse && root.mouseInControl
                            && !gameDelegate.overControlRow && !overflowButton.menuOpen
                        onShowsCursorTitleChanged: {
                            if (showsCursorTitle)
                                root.hoveredCard = gameDelegate
                            else if (root.hoveredCard === gameDelegate)
                                root.hoveredCard = null
                        }
                        Component.onDestruction: {
                            if (root.hoveredCard === gameDelegate)
                                root.hoveredCard = null
                        }

                        // The live row for this card, re-read whenever the scan
                        // publishes something new.
                        //
                        // Keyed on installDir, NOT on name. The scan publishes
                        // titles in pass 1 and only then resolves them against
                        // IGDB, and for a local game the canonical title replaces
                        // the folder name the card was published under. It updates
                        // the row in place and bumps artRevision instead of
                        // re-emitting gameListChanged, precisely so the grid is NOT
                        // rebuilt and the user's scroll position survives -- which
                        // means modelData here is a stale snapshot whose name may
                        // no longer match any live row. installDir is fixed at scan
                        // time, so it still does.
                        readonly property var liveDetails: {
                            if (!root.api) return null
                            // Owned on Steam, not installed: there is no live row,
                            // and a title lookup could land on some other copy of
                            // the game (an EA install of it, say).
                            if (gameDelegate.notInstalled) return null
                            const _ = root.api.artRevision   // dependency, deliberate
                            const byDir = root.api.gameDetailsForInstallDir(
                                              gameDelegate.modelData.installDir || "")
                            if (byDir && byDir.name) return byDir
                            // Nothing with that install directory (a favourite
                            // built from a different source, say): the title is the
                            // only key left.
                            return root.api.gameDetailsFor(gameDelegate.modelData.name)
                        }

                        // Canonical title once resolved, falling back to whatever
                        // the card was published with.
                        readonly property string liveName:
                            (gameDelegate.liveDetails && gameDelegate.liveDetails.name)
                                ? gameDelegate.liveDetails.name
                                : (gameDelegate.modelData.name || "")

                        // The three facts the caption under the title carries.
                        // Same live-row-first rule as liveName above: a session that
                        // just ended shows its new total without a rescan.
                        readonly property string playtimeLabel:
                            (gameDelegate.liveDetails && gameDelegate.liveDetails.playtime)
                                ? gameDelegate.liveDetails.playtime
                                : (gameDelegate.modelData.playtime || "0m")

                        // Live row first, like liveName and playtimeLabel above.
                        // modelData is the snapshot the card was published with, and
                        // during a cold scan that snapshot carries "Unknown" for
                        // every metadata slot until IGDB resolves the title. Reading
                        // it directly meant the caption stayed blank until something
                        // rebuilt the grid; through liveDetails it fills itself in
                        // as the scan lands, which is what artRevision is for.
                        readonly property string sourceLabel:
                            (gameDelegate.liveDetails && gameDelegate.liveDetails.source)
                                ? gameDelegate.liveDetails.source
                                : (gameDelegate.modelData.source || "")

                        readonly property bool fromSteam:
                            gameDelegate.sourceLabel === "Steam"

                        // An Epic Games Store row, installed or owned. Its
                        // installs are keyed by Epic's app name, not an appid.
                        readonly property bool fromEpic:
                            gameDelegate.sourceLabel === "Epic"

                        // A Switch ROM, played through an emulator.
                        readonly property bool fromSwitch:
                            gameDelegate.sourceLabel === "Switch"
                        readonly property string epicAppName:
                            gameDelegate.modelData.epicAppName || ""

                        // Lent by a Steam Family member: an installed row whose
                        // manifest names another owner, or a NOT INSTALLED row
                        // from the family's shared library.
                        readonly property bool familyShared:
                            (gameDelegate.liveDetails && gameDelegate.liveDetails.name)
                                ? gameDelegate.liveDetails.familyShared === true
                                : gameDelegate.modelData.familyShared === true

                        // A Local row the EA app launches. Live row first, as
                        // sourceLabel reads it.
                        readonly property bool fromEa:
                            (gameDelegate.liveDetails && gameDelegate.liveDetails.name)
                                ? gameDelegate.liveDetails.isEa === true
                                : gameDelegate.modelData.isEa === true

                        // A Local row the Riot Client launches, read the same way.
                        readonly property bool fromRiot:
                            (gameDelegate.liveDetails && gameDelegate.liveDetails.name)
                                ? gameDelegate.liveDetails.isRiot === true
                                : gameDelegate.modelData.isRiot === true

                        // applyGameMetadata() hands over the whole comma-separated
                        // list ("Role-playing (RPG), Simulator, Strategy"); only the
                        // first one fits under a 240px card.
                        //
                        // IGDB spells its genres out in full, and the long ones
                        // elide mid-word into "Role-playing (RP..." at this width.
                        // Where it carries an abbreviation in brackets that is both
                        // shorter and what anyone actually calls the genre, so
                        // prefer it: "Role-playing (RPG)" reads as "RPG".
                        readonly property string genreLabel: {
                            const live = gameDelegate.liveDetails
                            const g = ((live && live.genres)
                                       ? live.genres
                                       : gameDelegate.modelData.genres) || ""
                            if (g === "" || g === "Unknown") return ""
                            const first = g.split(",")[0].trim()
                            const abbreviated = first.match(/\(([^)]+)\)/)
                            return abbreviated ? abbreviated[1] : first
                        }

                        // Launching something that is not on the disk fails with
                        // nothing to show for it. Played holds uninstalled games,
                        // and so does Favorites -- a hearted Discover pick, or a
                        // played game since removed. Library rows are all installed.
                        readonly property bool launchable:
                            !gameDelegate.notInstalled
                            && ((root.activeTab !== "Played" && root.activeTab !== "Favorites")
                                || gameDelegate.modelData.installed === true)

                        // A Library row from the NOT INSTALLED toggle: owned on
                        // Steam, not on the disk. Dimmed, and INSTALL stands in
                        // for PLAY.
                        readonly property bool notInstalled:
                            gameDelegate.modelData.notInstalled === true

                        // This game's entry in the bridge's steamInstalls while
                        // Steam is downloading it, null otherwise. Keyed by appid
                        // as a string, which is how QML sees a QVariantMap's keys.
                        readonly property var installStatus: {
                            if (!root.api) return null
                            if (gameDelegate.fromEpic)
                                return gameDelegate.epicAppName !== ""
                                       ? (root.api.epicInstalls[gameDelegate.epicAppName] || null)
                                       : null
                            const id = gameDelegate.modelData.appid || 0
                            if (id <= 0) return null
                            return root.api.steamInstalls[String(id)] || null
                        }
                        readonly property bool installing: gameDelegate.installStatus !== null
                        // Still downloading -- once it reads "done" there is
                        // nothing left to cancel.
                        readonly property bool canCancel:
                            gameDelegate.installing && gameDelegate.installStatus.state !== "done"

                        function cancelInstall() {
                            if (!gameDelegate.canCancel || !root.api)
                                return
                            if (gameDelegate.fromEpic)
                                root.api.cancelEpicInstall(gameDelegate.epicAppName)
                            else
                                root.api.cancelSteamInstall(gameDelegate.modelData.appid)
                        }

                        readonly property bool isPaused:
                            gameDelegate.installing && gameDelegate.installStatus.state === "paused"

                        // The pause button's click, and X on the pad.
                        function togglePause() {
                            if (!gameDelegate.canCancel || !root.api)
                                return
                            if (gameDelegate.fromEpic) {
                                if (gameDelegate.isPaused)
                                    root.api.resumeEpicInstall(gameDelegate.epicAppName)
                                else
                                    root.api.pauseEpicInstall(gameDelegate.epicAppName)
                            } else if (gameDelegate.isPaused)
                                root.api.resumeSteamInstall(gameDelegate.modelData.appid)
                            else
                                root.api.pauseSteamInstall(gameDelegate.modelData.appid)
                        }

                        // The launcher's drive picker rather than Steam's dialog.
                        function install() {
                            if (!gameDelegate.notInstalled || gameDelegate.installing || !root.api)
                                return
                            if (gameDelegate.fromEpic) {
                                root.api.logEpic("EpicInstall", "INSTALL pressed on the card for "
                                                 + gameDelegate.liveName)
                                installPicker.openForEpic(gameDelegate.epicAppName,
                                                          gameDelegate.liveName, String(gameCover.rawSource),
                                                          gameDelegate.modelData.epicThirdParty || "")
                                return
                            }
                            installPicker.openFor(gameDelegate.modelData.appid,
                                                  gameDelegate.liveName, String(gameCover.rawSource))
                        }

                        // The art plus 71 for the caption, which is four rows of
                        // text, in a cell 80 taller than the art. The art itself is
                        // root.cardCoverWidth x root.cardCoverHeight, set by the
                        // size slider in Settings.
                        //
                        // The extra 16 across is room for the hover scale. The card
                        // grows 1.04x about its centre -- a few px past each side and
                        // the top -- and a delegate exactly the card's size put the
                        // first column flush with the grid's clipped left edge and the
                        // first row with its top, so both lost a sliver on hover.
                        width: root.cardCoverWidth + 16
                        // With nothing under the cover, only the hover-scale room.
                        height: root.cardCoverHeight + (root.coverOnlyCards ? 25 : 71)

                        // A fresh search answer or tab: rise and fade in, a beat
                        // after the card before it, as Browse's results do. Cards
                        // already up when the stamp lands replay too -- going back
                        // to Library does not rebuild its grid. Counted from the
                        // first row in view, so a scrolled grid does not wait out
                        // the cards above it.
                        transform: Translate { id: gameEnterShift }
                        function popIn() {
                            const firstShown = Math.floor(gameGrid.contentY / gameGrid.cellHeight)
                                               * gameGrid.columns
                            gameEnterPause.duration =
                                Math.max(0, Math.min(gameDelegate.index - firstShown, 12)) * 40
                            gameEnterAnim.stop()
                            gameDelegate.opacity = 0
                            gameEnterShift.y = 18
                            gameEnterAnim.start()
                        }
                        Component.onCompleted: {
                            if (Date.now() - root.popStamp <= 250)
                                gameDelegate.popIn()
                        }

                        // reuseItems: a card scrolled out is parked here and later
                        // handed another row rather than rebuilt, so neither
                        // Component.onCompleted nor a fresh set of property defaults
                        // happens again. Park it at rest -- no half-played pop-in,
                        // no glow armed for the old cover -- and on reuse do what
                        // onCompleted would have.
                        property bool pooled: false
                        GridView.onPooled: {
                            gameDelegate.pooled = true
                            gameEnterAnim.stop()
                            gameDelegate.opacity = 1.0
                            gameEnterShift.y = 0
                            gameGlow.armed = false
                        }
                        GridView.onReused: {
                            gameDelegate.pooled = false
                            if (Date.now() - root.popStamp <= 250)
                                gameDelegate.popIn()
                        }

                        Connections {
                            target: root
                            enabled: !gameDelegate.pooled
                            function onPopStampChanged() {
                                if (root.activeTab === "Library" || root.activeTab === "Favorites"
                                    || root.activeTab === "Played")
                                    gameDelegate.popIn()
                            }
                        }
                        SequentialAnimation {
                            id: gameEnterAnim
                            PauseAnimation { id: gameEnterPause }
                            ParallelAnimation {
                                NumberAnimation {
                                    target: gameDelegate; property: "opacity"
                                    to: 1.0; duration: 380; easing.type: Easing.OutCubic
                                }
                                NumberAnimation {
                                    target: gameEnterShift; property: "y"
                                    to: 0; duration: 380; easing.type: Easing.OutCubic
                                }
                            }
                        }

                        // Started by the card's own PLAY button and, for the pad,
                        // by root.controllerPlay() reaching through currentItem --
                        // the same shape as openTileMenu() below, and for the same
                        // reason: the delegate is what knows whether this row can
                        // be launched and what it is actually called.
                        function play() {
                            // X on a downloading card pauses or resumes it, the
                            // pad's counterpart of the pause button; R3 cancels
                            // (openTileMenu below).
                            if (gameDelegate.canCancel) {
                                gameDelegate.togglePause()
                                return
                            }
                            if (gameDelegate.notInstalled) {
                                gameDelegate.install()
                                return
                            }
                            if (!gameDelegate.launchable)
                                return
                            root.playGame(gameDelegate.liveName)
                        }

                        // Opened by the card's own button and, for the pad, by
                        // root.controllerOptions() reaching through currentItem.
                        function openTileMenu() {
                            // R3 on a downloading card is the close button over it.
                            if (gameDelegate.canCancel) {
                                gameDelegate.cancelInstall()
                                return
                            }
                            // Its actions all act on files that are not there.
                            if (gameDelegate.notInstalled)
                                return
                            tileMenu.openFor(overflowButton, gameDelegate.liveName,
                                             gameDelegate.modelData.installDir || "",
                                             // A ROM is not Vortex's to delete.
                                             gameDelegate.launchable && !gameDelegate.fromSwitch,
                                             // Confirmed first when Vortex deletes the
                                             // files itself: local games, and Epic
                                             // games Legendary installed.
                                             gameDelegate.sourceLabel === "Local"
                                             || (gameDelegate.fromEpic
                                                 && gameDelegate.modelData.epicViaLegendary === true),
                                             // Not on an uninstalled Favorites row.
                                             !(root.activeTab === "Favorites"
                                               && gameDelegate.modelData.installed !== true))
                        }

                        // Drawn on root's glowStage, behind the page: see
                        // CoverGlow.qml.
                        CoverGlow {
                            id: gameGlow
                            target: capsuleContainer
                            stage: glowStage
                            source: gameCover
                            lit: gameDelegate.highlighted
                        }

                        Column {
                            anchors.centerIn: parent
                            spacing: 12
                            // Above cardArea, so the play button drawn on the
                            // artwork can take its own clicks. Nothing else in here
                            // holds a MouseArea, so the card stays clickable
                            // everywhere the button is not.
                            z: 1

                            Rectangle {
                                id: capsuleContainer
                                width: root.cardCoverWidth; height: root.cardCoverHeight
                                opacity: gameDelegate.notInstalled && !gameDelegate.installing
                                         && !gameDelegate.highlighted ? 0.5 : 1.0
                                Behavior on opacity { NumberAnimation { duration: 150 } }
                                color: Theme.bgRaised; radius: 8
                                // No focus ring: the lift, the glow and the control
                                // row already mark the lit card.
                                border.color: Theme.borderControl
                                border.width: 2; clip: true

                                // See RoundedCorners.qml.
                                layer.enabled: true
                                layer.smooth: true
                                layer.effect: RoundedCorners { radius: capsuleContainer.radius }

                                // See CoverImage.qml: fades in on a cover's
                                // first appearance, shows at once after that.
                                CoverImage {
                                    id: gameCover
                                    anchors.fill: parent

                                    // Read through the bridge rather than straight
                                    // off modelData, because artwork arrives after
                                    // this card already exists. Falls back to the
                                    // snapshot so an already-cached cover still
                                    // shows on the very first frame.
                                    //
                                    // A not-installed card has no live row; its
                                    // replacement for a cover Steam does not have
                                    // comes from ownedSteamCover() instead.
                                    //
                                    // rawSource is the art's own URL; source is
                                    // that through the thumbnail provider. The
                                    // checks below go by rawSource.
                                    //
                                    // Let go while Recommendations, Wishlist or
                                    // Browse shows instead.
                                    source: root.activeTab === "Library" || root.activeTab === "Favorites"
                                            || root.activeTab === "Played"
                                            ? root.coverThumb(rawSource) : ""
                                    property url rawSource: {
                                        if (gameDelegate.notInstalled && root.api) {
                                            const _ = root.api.artRevision   // dependency, deliberate
                                            const swapped = root.api.ownedSteamCover(
                                                                gameDelegate.modelData.appid || 0)
                                            if (swapped) return swapped
                                        }
                                        return (gameDelegate.liveDetails && gameDelegate.liveDetails.coverPath)
                                               ? gameDelegate.liveDetails.coverPath
                                               : (gameDelegate.modelData.coverPath || "")
                                    }
                                    // Steam's header.jpg, the last stand-in, is a
                                    // wide banner: cropped to the card it loses
                                    // the title, so it is shown whole instead.
                                    fillMode: String(rawSource).endsWith("/header.jpg")
                                              ? Image.PreserveAspectFit : Image.PreserveAspectCrop

                                    // Steps a not-installed card down to the next
                                    // source (see ownedSteamCoverFailed()).
                                    // An unowned favourite's or played game's
                                    // cached live URL that died is re-asked
                                    // (see liveArtFailed()); others it ignores.
                                    onStatusChanged: {
                                        if (status !== Image.Error || !root.api)
                                            return
                                        if (gameDelegate.notInstalled && !gameDelegate.fromEpic)
                                            root.api.ownedSteamCoverFailed(
                                                gameDelegate.modelData.appid || 0, String(rawSource))
                                        root.api.liveArtFailed(gameDelegate.modelData.name || "",
                                                               String(rawSource))
                                    }

                                    // Decoded off the UI thread, and at a fixed size.
                                    // The covers are 600x900 (SteamGridDB's grid size,
                                    // larger for some local art), and a full synchronous
                                    // decode per card stalled the frame each new row
                                    // scrolled in on. With both dimensions set,
                                    // PreserveAspectCrop scales to cover and crops, same
                                    // as it draws; Qt applies the device pixel ratio
                                    // itself. 288x432 is the largest card the size
                                    // slider in Settings allows. Tracking the card
                                    // instead reloaded every cover -- and blanked it --
                                    // on each step of the slider.
                                    sourceSize.width: 288
                                    sourceSize.height: 432
                                }

                                // Only for a card with no art at all. Not merely
                                // "not Ready": an asynchronous cover is Loading for a
                                // few frames, and NO ART flashed on every card that
                                // scrolled in.
                                Column {
                                    anchors.centerIn: parent; spacing: 10
                                    visible: gameCover.status === Image.Null
                                             || gameCover.status === Image.Error
                                    Text { text: "NO ART"; color: Theme.textGhost; font.bold: true }
                                }

                                // Steam is downloading this game: a light sweeps
                                // across the cover with the progress on it. Under
                                // the focus strip, so the strip still lights the card.
                                InstallSweep {
                                    anchors.fill: parent
                                    visible: gameDelegate.installing
                                    reducedMotion: root.api ? root.api.reduceMotion : false
                                    percent: gameDelegate.installStatus ? gameDelegate.installStatus.percent : 0
                                    phase: gameDelegate.installStatus ? gameDelegate.installStatus.state : "starting"
                                    detail: {
                                        const s = gameDelegate.installStatus
                                        if (!s || s.state !== "downloading" || !s.bytesPerSecond) return ""
                                        return (s.bytesPerSecond / (1024 * 1024)).toFixed(1) + " MB/s"
                                    }
                                }

                                // ── Focus treatment ───────────────────────
                                //
                                // The strip and the play button arrive with the
                                // overflow button, on the same condition, so the
                                // whole card resolves in one step.
                                //
                                // The playtime pill and the INSTALLED badge used to
                                // live down here. They are in the caption now, which
                                // is what freed the bottom of the cover.
                                Item {
                                    // Flush with the capsule's own edges rather
                                    // than the content box inside its border: the
                                    // strip is meant to read as the bottom of the
                                    // card, so it spans the full width and sits on
                                    // the bottom edge. It paints over the border
                                    // along the way, which its 0.5 opacity lets
                                    // through.
                                    anchors.fill: parent

                                    visible: opacity > 0
                                    opacity: (gameDelegate.highlighted
                                              || overflowButton.menuOpen) ? 1.0 : 0.0
                                    Behavior on opacity { NumberAnimation { duration: 150 } }

                                    // The canvas blurs this strip, but a CSS filter
                                    // blurs the element's own content rather than
                                    // the backdrop, and the content is a smooth
                                    // gradient -- so the blur is very nearly a
                                    // no-op and a plain Rectangle stands in for it.
                                    // Worth the substitution: a MultiEffect here
                                    // would cost a framebuffer on every card in the
                                    // grid to soften two edges.
                                    Rectangle {
                                        id: focusScrim
                                        anchors {
                                            left: parent.left
                                            right: parent.right
                                            bottom: parent.bottom
                                        }
                                        height: Math.round(140 * root.cardScale)

                                        // Square: the capsule's mask rounds it along
                                        // with the art, and rounding it separately
                                        // would leave a crescent of bare art at the
                                        // corners.

                                        // Transparent at the top so the cover reads
                                        // straight into the wash, solid at the
                                        // bottom so the pill has full contrast under
                                        // it. No blanket opacity: the fade is in the
                                        // gradient, which keeps the bottom edge
                                        // properly opaque instead of leaving bright
                                        // artwork showing through it.
                                        gradient: Gradient {
                                            GradientStop { position: 0.0; color: "transparent" }
                                            GradientStop { position: 1.0; color: Theme.artScrim }
                                        }
                                    }

                                    // The white pill, in the bottom-left corner with
                                    // the overflow button opposite it: one control
                                    // row along the foot of the cover, sitting on
                                    // the solid end of the gradient, which is what
                                    // gives the white its contrast.
                                    Rectangle {
                                        id: playButton
                                        readonly property bool hovered:
                                            playArea.containsMouse && root.mouseInControl
                                        // PLAY, then LAUNCHING on white until the game
                                        // is up, then QUIT on red -- the same states
                                        // the details pages' button walks through.
                                        readonly property bool launching:
                                            !!root.api && root.api.launchingGames.indexOf(gameDelegate.liveName) >= 0
                                        readonly property bool running:
                                            !!root.api && root.api.runningGames.indexOf(gameDelegate.liveName) >= 0

                                        anchors.left: parent.left
                                        anchors.bottom: parent.bottom
                                        anchors.leftMargin: 10
                                        anchors.bottomMargin: 10
                                        // Grows to fit LAUNCHING, which is wider than
                                        // the pill PLAY and QUIT sit in.
                                        width: Math.max(96, playRow.implicitWidth + 32)
                                        height: 38; radius: 19
                                        Behavior on width { NumberAnimation { duration: 120 } }

                                        // Nothing to launch on a Played row whose
                                        // files are gone; the strip still reads fine
                                        // without it.
                                        visible: gameDelegate.launchable

                                        color: playButton.launching ? Theme.accent
                                             : playButton.running ? (playButton.hovered ? Theme.danger : Theme.dangerRest)
                                             : playButton.hovered ? Theme.playHover : Theme.accent
                                        Behavior on color { ColorAnimation { duration: 120 } }

                                        Row {
                                            id: playRow
                                            anchors.centerIn: parent
                                            spacing: 8

                                            // Same assets as the details pages' button.
                                            // Decoded at twice the drawn size so they
                                            // stay sharp on a scaled display. None
                                            // while launching: the label says it all.
                                            // X starts the game from the pad, so
                                            // with one connected its button takes
                                            // the triangle's place on PLAY.
                                            // Centred on the capitals of PLAY rather
                                            // than on the label's line box, which
                                            // carries the descender space below.
                                            PadGlyph {
                                                anchors.verticalCenter: parent.verticalCenter
                                                anchors.verticalCenterOffset:
                                                    playLabel.baselineOffset - playLabelMetrics.capHeight / 2
                                                    - playLabel.height / 2
                                                visible: root.padConnected && !playButton.launching
                                                         && !playButton.running
                                                button: "X"
                                                size: 26
                                            }
                                            FontMetrics {
                                                id: playLabelMetrics
                                                font: playLabel.font
                                            }
                                            Image {
                                                anchors.verticalCenter: parent.verticalCenter
                                                visible: !playButton.launching
                                                         && (playButton.running || !root.padConnected)
                                                source: playButton.running ? "assets/quit_hover.png"
                                                      : playButton.hovered ? "assets/play_hover.png" : "assets/play.png"
                                                sourceSize.width: 20
                                                sourceSize.height: 20
                                                width: 10; height: 10
                                                fillMode: Image.PreserveAspectFit
                                                smooth: true
                                            }

                                            Text {
                                                id: playLabel
                                                anchors.verticalCenter: parent.verticalCenter
                                                text: playButton.launching ? "LAUNCHING"
                                                    : playButton.running ? "QUIT" : "PLAY"
                                                color: !playButton.launching && (playButton.running || playButton.hovered)
                                                       ? Theme.textPrimary : Theme.textInverse
                                                font.pixelSize: 12
                                                font.bold: true
                                                font.letterSpacing: 1.5
                                            }
                                        }

                                        MouseArea {
                                            id: playArea
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: playButton.launching ? Qt.BusyCursor : Qt.PointingHandCursor
                                            // Nothing while a launch is under way;
                                            // quits once the game is up.
                                            onClicked: {
                                                if (playButton.running)
                                                    root.api.quitGame(gameDelegate.liveName)
                                                else if (!playButton.launching)
                                                    gameDelegate.play()
                                            }
                                        }
                                    }

                                    // INSTALL, where PLAY is on an installed card.
                                    // Opens the launcher's drive picker; the card
                                    // shows the download until Steam finishes it,
                                    // then becomes an installed one.
                                    Rectangle {
                                        id: installButton
                                        readonly property bool hovered:
                                            installArea.containsMouse && root.mouseInControl

                                        anchors.left: parent.left
                                        anchors.bottom: parent.bottom
                                        anchors.leftMargin: 10
                                        anchors.bottomMargin: 10
                                        width: installLabel.implicitWidth + 40
                                        height: 38; radius: 19
                                        visible: gameDelegate.notInstalled && !gameDelegate.installing

                                        color: installButton.hovered ? Theme.steamAccent : Theme.steamBg
                                        border.color: Theme.steamAccent
                                        Behavior on color { ColorAnimation { duration: 120 } }

                                        Text {
                                            id: installLabel
                                            anchors.centerIn: parent
                                            text: "INSTALL"
                                            color: installButton.hovered ? Theme.steamBg : Theme.steamAccent
                                            font.pixelSize: 12
                                            font.bold: true
                                            font.letterSpacing: 1.5
                                        }

                                        MouseArea {
                                            id: installArea
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: gameDelegate.install()
                                        }
                                    }

                                    // ── Overflow button ─────────────────────────
                                    //
                                    // Bottom-right, level with the play pill. Lives
                                    // on the art rather than over the delegate so it
                                    // scales with the cover and stays in line with
                                    // the pill; the Column's z keeps it above
                                    // cardArea for clicks, as it does the pill.
                                    //
                                    // Just the dots, no disc behind them.
                                    Item {
                                        id: overflowButton
                                        readonly property bool hovered:
                                            overflowArea.containsMouse && root.mouseInControl
                                        // While its own menu is open the menu's first
                                        // cell stands in for this button, so it steps
                                        // aside rather than being caught in the menu's
                                        // frosted backdrop as a smeared grey disc.
                                        readonly property bool menuOpen:
                                            tileMenu.visible
                                            && tileMenu.gameName === gameDelegate.liveName

                                        anchors.right: parent.right
                                        anchors.verticalCenter: playButton.verticalCenter
                                        anchors.rightMargin: 10
                                        width: 38; height: 38
                                        // No menu for a game that is not installed.
                                        visible: !gameDelegate.notInstalled

                                        opacity: overflowButton.menuOpen ? 0.0 : 1.0
                                        Behavior on opacity { NumberAnimation { duration: 150 } }

                                        // Drawn rather than typed: the ⋮ glyph renders
                                        // at a different weight and baseline in every
                                        // font, and the rest of this UI has no font
                                        // family set at all.
                                        Column {
                                            anchors.centerIn: parent
                                            spacing: 3
                                            Repeater {
                                                model: 3
                                                Rectangle {
                                                    width: 4; height: 4; radius: 2
                                                    color: overflowButton.hovered ? Theme.accent : Theme.bgDot
                                                }
                                            }
                                        }

                                        // Only the middle 22x26 takes the click --
                                        // the glyph plus a little margin; the item
                                        // stays 38px because the menu is laid over
                                        // its box.
                                        MouseArea {
                                            id: overflowArea
                                            anchors.centerIn: parent
                                            width: 22; height: 26
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                if (root.padActive)
                                                    gameGrid.currentIndex = gameDelegate.index
                                                gameDelegate.openTileMenu()
                                            }
                                        }
                                    }

                                    // Pauses the download, then resumes it: the
                                    // close button's twin, left of it. Two bars
                                    // while it runs, the play triangle while it
                                    // is paused. X does the same from the pad.
                                    Rectangle {
                                        id: pauseButton
                                        readonly property bool emphasized:
                                            pauseArea.containsMouse && root.mouseInControl

                                        anchors.right: cancelButton.left
                                        anchors.rightMargin: 10
                                        anchors.verticalCenter: cancelButton.verticalCenter
                                        width: 44; height: 44; radius: 10
                                        visible: gameDelegate.canCancel
                                        color: pauseButton.emphasized ? "#B32A2A2A" : "#80000000"
                                        border.width: pauseButton.emphasized ? 2 : 1
                                        border.color: pauseButton.emphasized ? Theme.focusRing : Theme.borderControl
                                        scale: pauseButton.emphasized ? 1.1 : 1.0

                                        Behavior on color { ColorAnimation { duration: 150 } }
                                        Behavior on scale { NumberAnimation { duration: 150; easing.type: Easing.OutQuart } }

                                        // Pause: two white bars in close.png's 20x20 box.
                                        Row {
                                            anchors.centerIn: parent
                                            spacing: 6
                                            visible: !gameDelegate.isPaused
                                            Rectangle { width: 6; height: 18; radius: 1.5; color: "white" }
                                            Rectangle { width: 6; height: 18; radius: 1.5; color: "white" }
                                        }
                                        // Play: the white triangle, nudged right so
                                        // its weight sits in the middle.
                                        Image {
                                            anchors.centerIn: parent
                                            anchors.horizontalCenterOffset: 1
                                            visible: gameDelegate.isPaused
                                            width: 20; height: 20
                                            source: "assets/play_hover.png"
                                            sourceSize.width: 40
                                            sourceSize.height: 40
                                            fillMode: Image.PreserveAspectFit
                                            smooth: true
                                        }
                                        MouseArea {
                                            id: pauseArea
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: gameDelegate.togglePause()
                                        }
                                    }

                                    // Cancels the download under way: the same
                                    // close button as the details page, in the
                                    // overflow button's corner, which a card that
                                    // is not installed leaves free. One click
                                    // stops Steam and deletes what it had
                                    // fetched; R3 does the same from the pad.
                                    Rectangle {
                                        id: cancelButton
                                        readonly property bool emphasized:
                                            cancelArea.containsMouse && root.mouseInControl

                                        anchors.right: parent.right
                                        anchors.rightMargin: 10
                                        anchors.verticalCenter: installButton.verticalCenter
                                        width: 44; height: 44; radius: 10
                                        visible: gameDelegate.canCancel
                                        color: cancelButton.emphasized ? "#B32A2A2A" : "#80000000"
                                        border.width: cancelButton.emphasized ? 2 : 1
                                        border.color: cancelButton.emphasized ? Theme.focusRing : Theme.borderControl
                                        scale: cancelButton.emphasized ? 1.1 : 1.0

                                        Behavior on color { ColorAnimation { duration: 150 } }
                                        Behavior on scale { NumberAnimation { duration: 150; easing.type: Easing.OutQuart } }

                                        // White X, decoded at twice the drawn size.
                                        Image {
                                            anchors.centerIn: parent
                                            width: 20; height: 20
                                            source: "assets/close.png"
                                            sourceSize.width: 40
                                            sourceSize.height: 40
                                            fillMode: Image.PreserveAspectFit
                                            smooth: true
                                        }
                                        MouseArea {
                                            id: cancelArea
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: gameDelegate.cancelInstall()
                                        }
                                    }
                                }

                                // Held while the card's menu is open: the button
                                // now rides the scale, and the menu is placed over
                                // it once, at the size it had when it opened.
                                scale: (gameDelegate.highlighted || overflowButton.menuOpen) ? 1.04 : 1.0
                                Behavior on scale { NumberAnimation { duration: 200; easing.type: Easing.OutQuart } }
                            }

                            Column {
                                anchors.horizontalCenter: parent.horizontalCenter
                                spacing: 4
                                // Nothing left to show here, so the cover centres
                                // alone rather than over an empty slot.
                                visible: !root.coverOnlyCards

                                // ── Title ───────────────────────────────────────
                                //
                                // Source mark, then the name. The mark is Library
                                // only, though this delegate also serves Favorites
                                // and Played: those two are already narrowed to
                                // games you know, and Library is the one grid you
                                // scan whole.
                                Row {
                                    id: titleRow
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    spacing: 6
                                    visible: !root.hideCardTitles

                                    readonly property bool showMark: root.activeTab === "Library"

                                    Item {
                                        visible: titleRow.showMark
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 16; height: 16

                                        // Steam's own colours, unfiltered: the mark
                                        // is the contrast between the pipe glyph and
                                        // the disc behind it, and whitening it costs
                                        // the glyph its ground. Decoded at the drawn
                                        // size -- the asset is 600x600, and handed
                                        // over whole it aliases badly at 16px.
                                        Image {
                                            anchors.fill: parent
                                            source: "assets/steam.png"
                                            sourceSize.width: 16
                                            sourceSize.height: 16
                                            fillMode: Image.PreserveAspectFit
                                            smooth: true
                                            visible: gameDelegate.fromSteam
                                        }

                                        // EA's own disc, unfiltered for the same
                                        // reason as Steam's. The asset is 1000x1000.
                                        Image {
                                            anchors.fill: parent
                                            source: "assets/ea.png"
                                            sourceSize.width: 16
                                            sourceSize.height: 16
                                            fillMode: Image.PreserveAspectFit
                                            smooth: true
                                            visible: gameDelegate.fromEa
                                        }

                                        // Riot's own disc, from the Riot Client's
                                        // icon, unfiltered like the two above. The
                                        // asset is 256x256.
                                        Image {
                                            anchors.fill: parent
                                            source: "assets/riot.png"
                                            sourceSize.width: 16
                                            sourceSize.height: 16
                                            fillMode: Image.PreserveAspectFit
                                            smooth: true
                                            visible: gameDelegate.fromRiot
                                        }

                                        // Epic's mark. The asset is 512x512.
                                        Image {
                                            anchors.fill: parent
                                            source: "assets/epic.png"
                                            sourceSize.width: 16
                                            sourceSize.height: 16
                                            fillMode: Image.PreserveAspectFit
                                            smooth: true
                                            visible: gameDelegate.fromEpic
                                        }

                                        // A handheld, white on transparent like
                                        // local.png. The asset is 96x96.
                                        Image {
                                            anchors.fill: parent
                                            source: "assets/switch.png"
                                            sourceSize.width: 16
                                            sourceSize.height: 16
                                            fillMode: Image.PreserveAspectFit
                                            smooth: true
                                            opacity: 0.8
                                            visible: gameDelegate.fromSwitch
                                        }

                                        // White on transparent, baked at build time.
                                        Image {
                                            anchors.fill: parent
                                            source: "assets/local.png"
                                            sourceSize.width: 16
                                            sourceSize.height: 16
                                            fillMode: Image.PreserveAspectFit
                                            smooth: true
                                            opacity: 0.7
                                            visible: !gameDelegate.fromSteam && !gameDelegate.fromEa
                                                     && !gameDelegate.fromRiot && !gameDelegate.fromEpic
                                                     && !gameDelegate.fromSwitch
                                        }
                                    }

                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: gameDelegate.liveName
                                        color: gameDelegate.highlighted ? Theme.textPrimary : Theme.textBody
                                        font.pixelSize: 15; font.weight: Font.DemiBold
                                        elide: Text.ElideRight
                                        // The cover less 20 across the whole row.
                                        width: Math.min(implicitWidth,
                                                        (titleRow.showMark ? root.cardCoverWidth - 20 - 16 - titleRow.spacing : root.cardCoverWidth - 20)
                                                        - (familyPill.visible ? familyPill.width + titleRow.spacing : 0))
                                    }

                                    // Lent by a Steam Family member. After the name
                                    // so the title still starts where every other
                                    // card's does.
                                    Rectangle {
                                        id: familyPill
                                        visible: titleRow.showMark && gameDelegate.familyShared
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: familyLabel.implicitWidth + 10
                                        height: 16; radius: 4
                                        color: Theme.steamBg
                                        border.color: Theme.steamAccent
                                        border.width: 1
                                        Text {
                                            id: familyLabel
                                            anchors.centerIn: parent
                                            text: "FAMILY"
                                            color: Theme.steamAccent
                                            font.pixelSize: 10
                                            font.bold: true
                                            font.letterSpacing: 0.8
                                        }
                                    }
                                }

                                // ── Caption ─────────────────────────────────────
                                //
                                // playtime · source · genre. This is where the two
                                // badges that used to sit on the artwork went. The
                                // covers are the point of the grid, and enough of
                                // them are missing in a real library that the
                                // caption often has to carry the card on its own.
                                //
                                // Library cards are title-only; Played and
                                // Favorites keep the caption.
                                Row {
                                    visible: root.activeTab !== "Library"
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    spacing: 7

                                    // Still the exception it always was: only the
                                    // Played tab holds games that are gone from the
                                    // disk, so only it earns the marker.
                                    Rectangle {
                                        visible: root.activeTab === "Played"
                                                 && gameDelegate.modelData.installed === true
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 6; height: 6; radius: 3
                                        color: Theme.positive
                                    }

                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        // "0m" is what the bridge returns for a game
                                        // that was never launched. An em dash says
                                        // that; a zero reads like a measurement.
                                        text: gameDelegate.playtimeLabel === "0m"
                                              ? "—" : gameDelegate.playtimeLabel
                                        color: Theme.textMuted
                                        font.pixelSize: 11
                                    }

                                    Text {
                                        visible: gameDelegate.genreLabel !== ""
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: "·"
                                        color: Theme.textGhost
                                        font.pixelSize: 11
                                    }

                                    Text {
                                        visible: gameDelegate.genreLabel !== ""
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: gameDelegate.genreLabel
                                        color: Theme.textMuted
                                        font.pixelSize: 11
                                        elide: Text.ElideRight
                                        width: Math.min(implicitWidth, 90)
                                    }
                                }
                            }
                        }

                        MouseArea {
                            id: cardArea
                            anchors.fill: parent; anchors.margins: 8; hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                // Keep the pad's place in sync when both are in use.
                                if (root.padActive)
                                    gameGrid.currentIndex = gameDelegate.index
                                launcherStage.aimAt(gameDelegate)
                                // Favorites and Played share this grid with the
                                // library but open the Browse-style page.
                                if (root.activeTab === "Favorites" || root.activeTab === "Played"
                                    || gameDelegate.notInstalled) {
                                    browseDetails.openForGame(gameDelegate.liveName, root.activeTab)
                                    return
                                }
                                detailPopup.launchOrigin = "Library"
                                detailPopup.selectedGameName = gameDelegate.liveName
                                detailPopup.open()
                            }
                        }
                    }
                }

                // Built on first visit; see ensurePage().
                Loader {
                    id: recLoader
                    property bool visited: false
                    active: visited
                    sourceComponent: recommendationPageComponent
                }
                Component {
                    id: recommendationPageComponent
                    Item {
                        id: recommendationPage
                        property alias flick: recommendationFlick

                        ColumnLayout {
                            anchors.fill: parent
                            spacing: 18

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 12

                                Text {
                                    text: "RECOMMENDATIONS"
                                    color: Theme.textPrimary
                                    font.pixelSize: 22
                                    font.bold: true
                                    font.letterSpacing: 2
                                }

                                // The one line in this tab that is always on screen.
                                //
                                // The sections below scroll, and with enough library
                                // picks the DISCOVER heading — and every explanation
                                // attached to it — sits past the fold, so a user with
                                // rejected credentials saw a working-looking library
                                // and no hint that anything was wrong. Whatever is
                                // actually blocking gets said here instead.
                                Text {
                                    readonly property string blocker:
                                        root.api ? root.api.authBlocker : ""
                                    readonly property bool downloadingCatalog:
                                        root.api ? root.api.catalogRefreshing : false

                                    text: {
                                        if (!root.api) return "Recommendations not loaded"
                                        if (downloadingCatalog) {
                                            const n = root.api.catalogFetched
                                            // Discover already has picks: this is the
                                            // periodic refresh, not first-time setup,
                                            // and the current picks stay until it ends.
                                            const list = root.api.recommendationList || []
                                            const refreshing = list.some(function (item) {
                                                return item.section === "discover"
                                            })
                                            return (refreshing ? "Updating catalog in the background"
                                                               : root.api.catalogPhase)
                                                 + (n > 0 ? " — " + n + " games downloaded"
                                                          : refreshing ? ""
                                                                       : " — this runs once, a few minutes")
                                        }
                                        if (blocker !== "") return blocker
                                        return root.api.recommendationStatus
                                    }

                                    // Amber for a real blocker, so it reads as
                                    // something to act on rather than as status noise.
                                    color: (blocker !== "" && !downloadingCatalog) ? Theme.caution : Theme.textMuted
                                    font.pixelSize: 13
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }
                            }

                            // Two independently ranked lists. Ranked together, discovery
                            // wins every slot on numbers alone — the IGDB catalog is
                            // ~200x larger than the unplayed library — and games the
                            // user could actually launch right now disappear.
                            Flickable {
                                id: recommendationFlick
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                clip: true
                                contentHeight: recommendationSections.height
                                // pageContent's bottom margin, as on the library grid.
                                bottomMargin: 40
                                ScrollBar.vertical: VortexScrollBar { }
                                WheelScroller { view: recommendationFlick }

                                Column {
                                    id: recommendationSections
                                    width: parent.width
                                    spacing: 8

                                    Repeater {
                                        model: [
                                            { key: "library",  title: "FROM YOUR LIBRARY" },
                                            { key: "discover", title: "DISCOVER" },
                                            // The Settings platform picker's row. Absent
                                            // (no picks, so hidden) until a platform is
                                            // ticked and its games are downloaded.
                                            { key: "console",  title: "OTHER THAN PC" }
                                        ]

                                        delegate: Column {
                                            id: sectionColumn
                                            required property var modelData
                                            width: recommendationSections.width
                                            spacing: 6

                                            readonly property var picks: {
                                                if (!root.api || !root.api.recommendationList) return []
                                                return root.api.recommendationList.filter(function (item) {
                                                    // Fallback output carries no section; treat it as library.
                                                    return (item.section || "library") === sectionColumn.modelData.key
                                                })
                                            }

                                            // Discover keeps its heading when empty and
                                            // explains itself instead. Hiding it made
                                            // "the catalog was never downloaded" look
                                            // identical to "this feature does not
                                            // exist", which is how it went unnoticed.
                                            readonly property bool isDiscover:
                                                sectionColumn.modelData.key === "discover"
                                            readonly property bool igdbUsable: root.igdbWorking

                                            visible: sectionColumn.picks.length > 0
                                                     || (sectionColumn.isDiscover
                                                         && root.api
                                                         && !root.api.isRecommendationLoading)

                                            Text {
                                                text: sectionColumn.modelData.title
                                                color: Theme.textSecondary
                                                font.pixelSize: 14
                                                font.bold: true
                                                font.letterSpacing: 2
                                            }

                                            // ── Discover empty / downloading state ──
                                            Item {
                                                id: discoverEmptyState
                                                width: parent.width
                                                height: visible ? 92 : 0
                                                visible: sectionColumn.isDiscover
                                                         && sectionColumn.picks.length === 0

                                                readonly property bool downloading:
                                                    root.api ? root.api.catalogRefreshing : false

                                                Column {
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    spacing: 8

                                                    Row {
                                                        spacing: 12
                                                        visible: discoverEmptyState.downloading

                                                        BusyIndicator {
                                                            anchors.verticalCenter: parent.verticalCenter
                                                            running: parent.visible
                                                            implicitWidth: 22
                                                            implicitHeight: 22
                                                        }

                                                        Column {
                                                            spacing: 3
                                                            Text {
                                                                text: root.api ? root.api.catalogPhase : ""
                                                                color: Theme.textSecondary
                                                                font.pixelSize: 13
                                                            }
                                                            Text {
                                                                // A running count, not a
                                                                // percentage: IGDB is paged
                                                                // by keyset until the pages
                                                                // run out, so the total is
                                                                // genuinely unknown until
                                                                // the end.
                                                                text: (root.api && root.api.catalogFetched > 0)
                                                                      ? (root.api.catalogFetched
                                                                         + " games downloaded so far")
                                                                      : "This runs once and takes a few minutes."
                                                                color: Theme.textFaint
                                                                font.pixelSize: 11
                                                            }
                                                        }
                                                    }

                                                    Text {
                                                        visible: !discoverEmptyState.downloading
                                                                 && !sectionColumn.igdbUsable
                                                        width: 620
                                                        wrapMode: Text.WordWrap
                                                        color: Theme.textFaint
                                                        font.pixelSize: 12
                                                        // Says which of the two it is
                                                        // rather than guessing: keys
                                                        // absent and keys refused need
                                                        // different actions.
                                                        text: root.api && root.api.authBlocker !== ""
                                                              ? root.api.authBlocker
                                                              : ("Discover suggests games you don't own yet. "
                                                                 + "It needs free IGDB credentials — add them in "
                                                                 + "Settings and the catalogue downloads itself.")
                                                    }

                                                    Text {
                                                        visible: !discoverEmptyState.downloading
                                                                 && sectionColumn.igdbUsable
                                                        width: 620
                                                        wrapMode: Text.WordWrap
                                                        color: Theme.textFaint
                                                        font.pixelSize: 12
                                                        text: "Nothing to suggest yet. Play a few games so Vortex "
                                                            + "learns what you like, or refresh the catalogue "
                                                            + "from Settings."
                                                    }
                                                }
                                            }

                                            GridView {
                                                id: sectionGrid
                                                objectName: sectionColumn.modelData.key
                                                width: parent.width
                                                // Sized to content: the outer Flickable
                                                // scrolls, so an inner scroll area would
                                                // fight it.
                                                height: Math.ceil(sectionColumn.picks.length
                                                                  / sectionGrid.columns) * sectionGrid.cellHeight
                                                interactive: false
                                                // Same art size and column pitch as the
                                                // library grid -- including its elastic
                                                // gutters, so the two tabs line up at
                                                // any width. The card is the art plus an 88
                                                // caption, in a cell 128 taller than the
                                                // art: the library's card-in-cell with the
                                                // two extra caption lines added to both.
                                                readonly property int minCellWidth: root.cardMinCellWidth
                                                readonly property int columns:
                                                    Math.max(1, Math.floor(sectionGrid.width
                                                                           / sectionGrid.minCellWidth))

                                                cellWidth: sectionGrid.width > 0
                                                           ? Math.floor(sectionGrid.width / sectionGrid.columns)
                                                           : sectionGrid.minCellWidth
                                                cellHeight: root.cardCoverHeight + 128
                                                model: sectionColumn.picks

                                                Component.onCompleted: {
                                                    if (sectionColumn.modelData.key === "library")
                                                        root.libraryPickGridRef = sectionGrid
                                                    else if (sectionColumn.modelData.key === "console")
                                                        root.consoleGridRef = sectionGrid
                                                    else
                                                        root.discoverGridRef = sectionGrid
                                                }

                                                currentIndex: -1
                                                onCountChanged: {
                                                    if (!root.padActive || sectionGrid.count === 0)
                                                        sectionGrid.currentIndex = -1
                                                    else if (sectionGrid.currentIndex < 0)
                                                        sectionGrid.currentIndex = 0
                                                }

                                                delegate: Item {
                                                    id: recommendationDelegate
                                                    required property var modelData
                                                    required property int index

                                                    readonly property bool isFocusedSection:
                                                        root.recFocus === sectionColumn.modelData.key
                                                    readonly property bool highlighted:
                                                        (recommendationArea.containsMouse && root.mouseInControl)
                                                        || (recommendationDelegate.GridView.isCurrentItem
                                                            && recommendationDelegate.isFocusedSection
                                                            && root.padInControl)

                                                    // 256 for the hover scale's
                                                    // overhang, as in the library grid
                                                    // -- which also keeps the two tabs'
                                                    // columns lined up.
                                                    width: root.cardCoverWidth + 16
                                                    height: root.cardCoverHeight + 88

                                                    // The tab pop-in, as on the library
                                                    // grid. Both sections sit in one
                                                    // Flickable and their grids never
                                                    // scroll, so the beat is counted
                                                    // from where the card is on screen
                                                    // rather than from its index.
                                                    transform: Translate { id: recommendationEnterShift }
                                                    function popIn() {
                                                        const shownY = sectionColumn.y + sectionGrid.y
                                                                       + recommendationDelegate.y
                                                                       - recommendationFlick.contentY
                                                        const slot = Math.floor(shownY / sectionGrid.cellHeight)
                                                                     * sectionGrid.columns
                                                                     + recommendationDelegate.index % sectionGrid.columns
                                                        recommendationEnterPause.duration =
                                                            Math.max(0, Math.min(slot, 12)) * 40
                                                        recommendationEnterAnim.stop()
                                                        recommendationDelegate.opacity = 0
                                                        recommendationEnterShift.y = 18
                                                        recommendationEnterAnim.start()
                                                    }
                                                    Component.onCompleted: {
                                                        if (Date.now() - root.popStamp <= 250)
                                                            recommendationDelegate.popIn()
                                                    }
                                                    Connections {
                                                        target: root
                                                        function onPopStampChanged() {
                                                            if (root.activeTab === "Recommendations")
                                                                recommendationDelegate.popIn()
                                                        }
                                                    }
                                                    SequentialAnimation {
                                                        id: recommendationEnterAnim
                                                        PauseAnimation { id: recommendationEnterPause }
                                                        ParallelAnimation {
                                                            NumberAnimation {
                                                                target: recommendationDelegate; property: "opacity"
                                                                to: 1.0; duration: 380; easing.type: Easing.OutCubic
                                                            }
                                                            NumberAnimation {
                                                                target: recommendationEnterShift; property: "y"
                                                                to: 0; duration: 380; easing.type: Easing.OutCubic
                                                            }
                                                        }
                                                    }

                                                    // Top-anchored, not centred: the
                                                    // reason line is one or two lines
                                                    // depending on the title, and
                                                    // centring pushed the art of the
                                                    // two-line cards up out of line
                                                    // with its neighbours.
                                                    CoverGlow {
                                                        target: recommendationCard
                                                        stage: glowStage
                                                        source: recommendationCover
                                                        lit: recommendationDelegate.highlighted
                                                    }

                                                    Column {
                                                        anchors.top: parent.top
                                                        anchors.horizontalCenter: parent.horizontalCenter
                                                        spacing: 0

                                                        Rectangle {
                                                            id: recommendationCard
                                                            width: root.cardCoverWidth
                                                            height: root.cardCoverHeight
                                                            radius: 8
                                                            color: Theme.bgSurface
                                                            border.width: 2
                                                            border.color: Theme.borderMuted
                                                            clip: true
                                                            // See RoundedCorners.qml.
                                                            layer.enabled: true
                                                            layer.smooth: true
                                                            layer.effect: RoundedCorners { radius: recommendationCard.radius }

                                                            CoverImage {
                                                                id: recommendationCover
                                                                anchors.fill: parent
                                                                property string rawSource: recommendationDelegate.modelData.coverPath || ""
                                                                // Let go while another tab shows.
                                                                source: root.activeTab === "Recommendations"
                                                                        ? root.coverThumb(rawSource) : ""
                                                                fillMode: Image.PreserveAspectCrop
                                                                // At the card's size, as the library
                                                                // grid does. The thumbnail provider
                                                                // never upscales, so IGDB's 264x374
                                                                // remote covers stay as they are and
                                                                // local 600x900 art shrinks.
                                                                sourceSize: Qt.size(recommendationCard.width,
                                                                                    recommendationCard.height)
                                                                // A dead cached URL is asked again.
                                                                onStatusChanged: if (status === Image.Error && root.api)
                                                                    root.api.liveArtFailed(recommendationDelegate.modelData.name || "",
                                                                                           rawSource)
                                                            }

                                                            // Already-saved marker. The wishlist never affects
                                                            // ranking, so a saved game keeps appearing here —
                                                            // this just shows you already have it.
                                                            Rectangle {
                                                                visible: root.api
                                                                         && !recommendationDelegate.modelData.matched
                                                                         && root.api.isWishlisted(recommendationDelegate.modelData.name)
                                                                anchors.right: parent.right
                                                                anchors.top: parent.top
                                                                anchors.margins: 10
                                                                width: 30; height: 30; radius: 15
                                                                color: Theme.overlayStrong
                                                                border.color: Theme.borderControl
                                                                HeartBoxIcon {
                                                                    anchors.centerIn: parent
                                                                    size: 24
                                                                    active: true
                                                                    animateChanges: false
                                                                }
                                                            }

                                                            // Steam's verdict on a game IGDB has
                                                            // too few ratings for -- the reason
                                                            // it is in the catalog at all, e.g.
                                                            // "Steam · Very Positive (950)".
                                                            // Every other card carries none.
                                                            Rectangle {
                                                                readonly property string label:
                                                                    recommendationDelegate.modelData.steamLabel || ""
                                                                visible: label !== ""
                                                                anchors.left: parent.left
                                                                anchors.bottom: parent.bottom
                                                                anchors.margins: 10
                                                                width: Math.min(steamLabelText.implicitWidth + 16,
                                                                                parent.width - 20)
                                                                height: 24; radius: 12
                                                                color: Theme.steamBg
                                                                border.color: Theme.steamAccent
                                                                Text {
                                                                    id: steamLabelText
                                                                    anchors.fill: parent
                                                                    anchors.leftMargin: 8
                                                                    anchors.rightMargin: 8
                                                                    verticalAlignment: Text.AlignVCenter
                                                                    text: parent.label
                                                                    color: Theme.textPrimary
                                                                    font.pixelSize: 11
                                                                    font.bold: true
                                                                    elide: Text.ElideRight
                                                                }
                                                            }

                                                            // Where a non-PC pick can be played.
                                                            // Only the Settings platform picker
                                                            // lets one through, and PC picks
                                                            // carry an empty string, so their
                                                            // cards are unchanged.
                                                            Rectangle {
                                                                readonly property string label:
                                                                    recommendationDelegate.modelData.platforms || ""
                                                                visible: label !== ""
                                                                anchors.left: parent.left
                                                                anchors.top: parent.top
                                                                anchors.margins: 10
                                                                // Leaves room for the wishlist marker on the right.
                                                                width: Math.min(platformText.implicitWidth + 16,
                                                                                parent.width - 60)
                                                                height: 24; radius: 12
                                                                color: Theme.overlayStrong
                                                                border.color: Theme.borderControl
                                                                Text {
                                                                    id: platformText
                                                                    anchors.fill: parent
                                                                    anchors.leftMargin: 8
                                                                    anchors.rightMargin: 8
                                                                    verticalAlignment: Text.AlignVCenter
                                                                    text: parent.label
                                                                    color: Theme.textBody
                                                                    font.pixelSize: 11
                                                                    font.bold: true
                                                                    elide: Text.ElideRight
                                                                }
                                                            }

                                                            Column {
                                                                anchors.centerIn: parent
                                                                spacing: 8
                                                                visible: recommendationCover.status === Image.Null || recommendationCover.status === Image.Error

                                                                Text {
                                                                    anchors.horizontalCenter: parent.horizontalCenter
                                                                    text: "ML PICK"
                                                                    color: Theme.textGhost
                                                                    font.pixelSize: 18
                                                                    font.bold: true
                                                                    font.letterSpacing: 2
                                                                }

                                                                Text {
                                                                    anchors.horizontalCenter: parent.horizontalCenter
                                                                    width: root.cardCoverWidth - 20
                                                                    text: recommendationDelegate.modelData.matched ? "NO ART" : "NOT IN LIBRARY"
                                                                    color: Theme.textFaint
                                                                    font.pixelSize: 12
                                                                    horizontalAlignment: Text.AlignHCenter
                                                                }
                                                            }

                                                            scale: recommendationDelegate.highlighted ? 1.04 : 1.0
                                                            Behavior on scale { NumberAnimation { duration: 200; easing.type: Easing.OutQuart } }
                                                        }

                                                        // ── Caption ──
                                                        //
                                                        // One fixed-height block with a
                                                        // reserved slot per line, so a
                                                        // card's geometry never depends
                                                        // on how long its title is or
                                                        // whether it has a match figure.
                                                        // Letting the text size itself
                                                        // is what made the grid ragged:
                                                        // a two-line reason pushed the
                                                        // lines below it down, and a
                                                        // missing match line collapsed
                                                        // the slot altogether, so no two
                                                        // captions shared a baseline.
                                                        Item {
                                                            width: root.cardCoverWidth
                                                            height: 88

                                                            Text {
                                                                id: recommendationTitle
                                                                anchors.top: parent.top
                                                                anchors.topMargin: 12
                                                                anchors.horizontalCenter: parent.horizontalCenter
                                                                width: root.cardCoverWidth - 20
                                                                height: 20
                                                                text: recommendationDelegate.modelData.name
                                                                color: recommendationDelegate.highlighted ? Theme.textPrimary : Theme.textBody
                                                                font.pixelSize: 15
                                                                font.weight: Font.DemiBold
                                                                horizontalAlignment: Text.AlignHCenter
                                                                verticalAlignment: Text.AlignVCenter
                                                                elide: Text.ElideRight
                                                            }

                                                            // Replaces the score badge. MMR reorders picks for
                                                            // variety, so the numbers were not monotonically
                                                            // descending and read as a bug; the reason is what
                                                            // the player can actually act on.
                                                            //
                                                            // Two lines are always reserved, at a fixed line
                                                            // height so the box is exactly 2 × 15 whatever the
                                                            // font metrics do, and the text is centred inside
                                                            // them — a one-line reason then sits optically
                                                            // centred instead of hugging the top of a visibly
                                                            // empty box.
                                                            Text {
                                                                id: recommendationReason
                                                                anchors.top: recommendationTitle.bottom
                                                                anchors.topMargin: 6
                                                                anchors.horizontalCenter: parent.horizontalCenter
                                                                width: root.cardCoverWidth - 20
                                                                height: 30
                                                                text: recommendationDelegate.modelData.reason || ""
                                                                color: Theme.textFaint
                                                                font.pixelSize: 11
                                                                lineHeight: 15
                                                                lineHeightMode: Text.FixedHeight
                                                                horizontalAlignment: Text.AlignHCenter
                                                                verticalAlignment: Text.AlignVCenter
                                                                wrapMode: Text.WordWrap
                                                                maximumLineCount: 2
                                                                elide: Text.ElideRight
                                                            }

                                                            // How strong the link above
                                                            // actually is.
                                                            //
                                                            // The reason line names one of
                                                            // your games; on its own that
                                                            // is an assertion. recommend.py
                                                            // already computes the cosine
                                                            // behind it (inspiredBy, from
                                                            // scoring.inspiration_sources)
                                                            // and used to throw it away, so
                                                            // showing the top match costs
                                                            // nothing and turns the claim
                                                            // into something checkable.
                                                            // Click the card for the full
                                                            // per-mood breakdown in the
                                                            // console.
                                                            //
                                                            // Fades out rather than hiding:
                                                            // visible:false would give the
                                                            // cards without one a shorter
                                                            // caption than their neighbours.
                                                            Text {
                                                                readonly property var topMatch: {
                                                                    const list = recommendationDelegate.modelData.inspiredBy
                                                                    return (list && list.length > 0) ? list[0] : null
                                                                }

                                                                anchors.top: recommendationReason.bottom
                                                                anchors.topMargin: 6
                                                                anchors.horizontalCenter: parent.horizontalCenter
                                                                height: 14
                                                                opacity: (topMatch !== null
                                                                          && recommendationDelegate.modelData.reason
                                                                          && String(recommendationDelegate.modelData.reason).indexOf("Because you") === 0)
                                                                         ? 1.0 : 0.0
                                                                text: topMatch
                                                                      ? (Math.round(topMatch.similarity * 100) + "% match")
                                                                      : ""
                                                                color: Theme.textGhost
                                                                font.pixelSize: 10
                                                                font.letterSpacing: 0.5
                                                                verticalAlignment: Text.AlignVCenter
                                                            }
                                                        }
                                                    }

                                                    MouseArea {
                                                        id: recommendationArea
                                                        anchors.fill: parent
                                                        anchors.leftMargin: 8; anchors.rightMargin: 8
                                                        hoverEnabled: true
                                                        cursorShape: Qt.PointingHandCursor
                                                        // Opens the Browse-style page, owned or
                                                        // not: it resolves the pick by name.
                                                        onClicked: {
                                                            if (root.padActive) {
                                                                root.recFocus = sectionColumn.modelData.key
                                                                sectionGrid.currentIndex = recommendationDelegate.index
                                                            }
                                                            if (root.api)
                                                                root.api.logRecommendationClick(
                                                                    recommendationDelegate.modelData.name,
                                                                    recommendationDelegate.index + 1)
                                                            launcherStage.aimAt(recommendationDelegate)
                                                            browseDetails.openForGame(
                                                                recommendationDelegate.modelData.name,
                                                                "Recommendations")
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            Text {
                                Layout.alignment: Qt.AlignHCenter
                                visible: root.api && !root.api.isRecommendationLoading
                                         && root.api.recommendationList
                                         && root.api.recommendationList.length === 0
                                text: "NO RECOMMENDATIONS YET"
                                color: Theme.textGhost
                                font.pixelSize: 18
                                font.bold: true
                                font.letterSpacing: 2
                            }
                        }
                    }

                    // ── Wishlist ────────────────────────────────────────────────────
                    // Renders entirely from wishlist.json, which stores a metadata
                    // snapshot per entry. Wishlisted games are unowned, so there is no
                    // library row to read — and this way the tab still works with
                    // Postgres stopped and no network.
                }

                Loader {
                    id: wishlistLoader
                    property bool visited: false
                    active: visited
                    sourceComponent: wishlistPageComponent
                }
                Component {
                    id: wishlistPageComponent
                    Item {
                        property alias grid: wishlistGrid
                        GridView {
                            id: wishlistGrid
                            anchors.fill: parent
                            clip: true
                            // Elastic gutters, as on the library grid above.
                            readonly property int minCellWidth: root.cardMinCellWidth
                            readonly property int columns:
                                Math.max(1, Math.floor(wishlistGrid.width / wishlistGrid.minCellWidth))

                            cellWidth: wishlistGrid.width > 0
                                       ? Math.floor(wishlistGrid.width / wishlistGrid.columns)
                                       : wishlistGrid.minCellWidth
                            cellHeight: root.cardCoverHeight + 80
                            // pageContent's bottom margin, as on the library grid.
                            bottomMargin: 40
                            model: {
                                const list = root.api && root.api.wishlistGames ? root.api.wishlistGames : []
                                if (root.searchText.trim() === "")
                                    return list
                                return list.filter(function(game) {
                                    return root.matchesSearch([game.name])
                                })
                            }

                            ScrollBar.vertical: VortexScrollBar { }
                            WheelScroller { view: wishlistGrid }

                            currentIndex: -1

                            // Same as gameGrid.restoreY, for the same reason: removing
                            // a game from the wishlist rebuilds wishlistGames.
                            property real restoreY: -1

                            function restoreScroll() {
                                if (wishlistGrid.restoreY < 0)
                                    return
                                wishlistGrid.contentY = Math.max(0, Math.min(
                                    wishlistGrid.restoreY,
                                    wishlistGrid.contentHeight + wishlistGrid.bottomMargin - wishlistGrid.height))
                            }

                            onContentHeightChanged: wishlistGrid.restoreScroll()

                            onCountChanged: {
                                wishlistGrid.restoreScroll()

                                if (!root.padActive || wishlistGrid.count === 0)
                                    wishlistGrid.currentIndex = -1
                                else if (wishlistGrid.currentIndex < 0)
                                    wishlistGrid.currentIndex = 0
                            }

                            Text {
                                anchors.centerIn: parent
                                visible: wishlistGrid.count === 0 && root.searchText.trim() !== ""
                                text: "NO MATCHES FOR \u201C" + root.searchText.trim() + "\u201D"
                                width: wishlistGrid.width - 80
                                horizontalAlignment: Text.AlignHCenter
                                elide: Text.ElideMiddle
                                color: Theme.textGhost
                                font.pixelSize: 16
                                font.bold: true
                                font.letterSpacing: 2
                            }

                            Text {
                                anchors.centerIn: parent
                                visible: wishlistGrid.count === 0 && root.searchText.trim() === ""
                                text: "NOTHING WISHLISTED YET\nOpen a Discover pick and tap Add to Wishlist"
                                horizontalAlignment: Text.AlignHCenter
                                color: Theme.textGhost
                                font.pixelSize: 16
                                font.bold: true
                                font.letterSpacing: 2
                            }

                            delegate: Item {
                                id: wishlistDelegate
                                required property var modelData
                                required property int index

                                readonly property bool highlighted:
                                    (wishlistArea.containsMouse && root.mouseInControl)
                                    || (wishlistDelegate.GridView.isCurrentItem && root.padInControl)

                                // Same card as the library grid: 240x360 art in a
                                // 240x415 cell, so switching tabs doesn't resize them.
                                // Padded to 256x431 for the hover scale, as there.
                                width: root.cardCoverWidth + 16
                                height: root.cardCoverHeight + 71

                                // The search and tab pop-in, as on the library grid above.
                                transform: Translate { id: wishlistEnterShift }
                                function popIn() {
                                    const firstShown = Math.floor(wishlistGrid.contentY / wishlistGrid.cellHeight)
                                                       * wishlistGrid.columns
                                    wishlistEnterPause.duration =
                                        Math.max(0, Math.min(wishlistDelegate.index - firstShown, 12)) * 40
                                    wishlistEnterAnim.stop()
                                    wishlistDelegate.opacity = 0
                                    wishlistEnterShift.y = 18
                                    wishlistEnterAnim.start()
                                }
                                Component.onCompleted: {
                                    if (Date.now() - root.popStamp <= 250)
                                        wishlistDelegate.popIn()
                                }
                                Connections {
                                    target: root
                                    function onPopStampChanged() {
                                        if (root.activeTab === "Wishlist")
                                            wishlistDelegate.popIn()
                                    }
                                }
                                SequentialAnimation {
                                    id: wishlistEnterAnim
                                    PauseAnimation { id: wishlistEnterPause }
                                    ParallelAnimation {
                                        NumberAnimation {
                                            target: wishlistDelegate; property: "opacity"
                                            to: 1.0; duration: 380; easing.type: Easing.OutCubic
                                        }
                                        NumberAnimation {
                                            target: wishlistEnterShift; property: "y"
                                            to: 0; duration: 380; easing.type: Easing.OutCubic
                                        }
                                    }
                                }

                                CoverGlow {
                                    target: wishlistCard
                                    stage: glowStage
                                    source: wishlistCover
                                    lit: wishlistDelegate.highlighted
                                }

                                Column {
                                    anchors.centerIn: parent
                                    spacing: 12

                                    Rectangle {
                                        id: wishlistCard
                                        width: root.cardCoverWidth
                                        height: root.cardCoverHeight
                                        radius: 8
                                        color: Theme.bgSurface
                                        border.width: 2
                                        border.color: Theme.borderMuted
                                        clip: true
                                        // See RoundedCorners.qml.
                                        layer.enabled: true
                                        layer.smooth: true
                                        layer.effect: RoundedCorners { radius: wishlistCard.radius }

                                        CoverImage {
                                            id: wishlistCover
                                            anchors.fill: parent
                                            property string rawSource: wishlistDelegate.modelData.coverPath || ""
                                            // Let go while another tab shows.
                                            source: root.activeTab === "Wishlist"
                                                    ? root.coverThumb(rawSource) : ""
                                            fillMode: Image.PreserveAspectCrop
                                            // Same as the recommendation cards.
                                            sourceSize: Qt.size(wishlistCard.width, wishlistCard.height)
                                            // A dead cached URL is asked again.
                                            onStatusChanged: if (status === Image.Error && root.api)
                                                root.api.liveArtFailed(wishlistDelegate.modelData.name || "",
                                                                       rawSource)
                                        }

                                        Text {
                                            anchors.centerIn: parent
                                            visible: wishlistCover.status === Image.Null || wishlistCover.status === Image.Error
                                            text: "NOT IN LIBRARY"
                                            color: Theme.textFaint
                                            font.pixelSize: 12
                                        }

                                        scale: wishlistDelegate.highlighted ? 1.04 : 1.0
                                        Behavior on scale { NumberAnimation { duration: 200; easing.type: Easing.OutQuart } }
                                    }

                                    Column {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        spacing: 4

                                        Text {
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            width: root.cardCoverWidth - 20
                                            text: wishlistDelegate.modelData.name
                                            color: wishlistDelegate.highlighted ? Theme.textPrimary : Theme.textBody
                                            font.pixelSize: 15
                                            font.weight: Font.DemiBold
                                            horizontalAlignment: Text.AlignHCenter
                                            elide: Text.ElideRight
                                        }

                                        Text {
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            width: root.cardCoverWidth - 20
                                            text: wishlistDelegate.modelData.developer || ""
                                            color: Theme.textFaint
                                            font.pixelSize: 11
                                            horizontalAlignment: Text.AlignHCenter
                                            elide: Text.ElideRight
                                        }
                                    }
                                }

                                MouseArea {
                                    id: wishlistArea
                                    anchors.fill: parent
                                    anchors.margins: 8
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        if (root.padActive)
                                            wishlistGrid.currentIndex = wishlistDelegate.index
                                        launcherStage.aimAt(wishlistDelegate)
                                        browseDetails.openForGame(wishlistDelegate.modelData.name, "Wishlist")
                                    }
                                }
                            }
                        }
                    }

                    // ── Browse ──────────────────────────────────────────────────────
                    // The whole IGDB catalog rather than the user's own lists. See
                    // BrowsePage.qml; results open BrowseDetails, not GameDetails.
                }

                Loader {
                    id: browseLoader
                    property bool visited: false
                    active: visited
                    sourceComponent: Component {
                        BrowsePage {
                            id: browsePage
                            // Lets go of its covers while another tab shows.
                            current: root.activeTab === "Browse"
                            backgrounded: root.backgrounded
                            cardCoverWidth: root.cardCoverWidth
                            cardCoverHeight: root.cardCoverHeight
                            cardMinCellWidth: root.cardMinCellWidth
                            igdbConfigured: root.igdbConfigured
                            padActive: root.padActive
                            padInControl: root.padInControl
                            padConnected: root.padConnected
                            glowStage: glowStage
                            onOpenRequested: (item, card) => {
                                launcherStage.aimAt(card)
                                browseDetails.openFor(item)
                            }
                            onSettingsRequested: settingsWindow.open()
                        }
                    }
                }
            }
        }

        // ── Cursor title ────────────────────────────────────────────────────────
        //
        // The hovered library card's full title, just under the pointer. The
        // caption under the cover elides long names; this never does short of
        // the window's width. Out here rather than in the delegate so the grid's
        // clip cannot cut it off at the view's edge.
        //
        // The handler tracks the pointer across the whole stage -- it is
        // passive, so it sees the card's buttons as well as the card -- and the
        // card says only whether to show and what.
        HoverHandler {
            id: stageHover
        }

        Rectangle {
            id: cursorTitle
            readonly property Item card: root.hoveredCard
            readonly property string title: card ? card.liveName : ""
            // The last title shown, held while the label fades out so it
            // does not blank first.
            property string shownTitle: ""
            onTitleChanged: if (title !== "") shownTitle = title

            // Only once the pointer has rested: any movement hides the label,
            // and it comes back after restDelay of stillness. Compared by hand
            // rather than trusting every change signal, since the window can
            // redeliver hover at the same spot as cards animate under it.
            readonly property int restDelay: 500
            property bool rested: false
            property point lastPosition: Qt.point(-1, -1)
            readonly property point cursorPosition: stageHover.point.position
            onCursorPositionChanged: {
                if (cursorPosition.x === lastPosition.x && cursorPosition.y === lastPosition.y)
                    return
                lastPosition = cursorPosition
                rested = false
                restTimer.restart()
            }
            // A new card starts its own wait, even if the pointer arrived on
            // it by something else moving (a scroll, the grid reflowing).
            onCardChanged: {
                rested = false
                restTimer.restart()
            }

            Timer {
                id: restTimer
                interval: cursorTitle.restDelay
                onTriggered: cursorTitle.rested = true
            }

            // Centred under the pointer, clear of the arrow, kept inside the
            // stage at its edges.
            x: Math.max(8, Math.min(launcherStage.width - width - 8,
                                    Math.round(stageHover.point.position.x - width / 2)))
            y: Math.min(launcherStage.height - height - 8,
                        Math.round(stageHover.point.position.y + 24))
            width: Math.min(cursorTitleLabel.implicitWidth + 20, launcherStage.width - 16)
            height: cursorTitleLabel.implicitHeight + 10
            radius: 6
            color: Theme.overlayStrong
            border.color: Theme.borderStrong
            border.width: 1

            visible: opacity > 0
            opacity: card !== null && stageHover.hovered && title !== "" && rested ? 1.0 : 0.0
            Behavior on opacity { NumberAnimation { duration: 100 } }

            Text {
                id: cursorTitleLabel
                anchors.centerIn: parent
                width: Math.min(implicitWidth, parent.width - 20)
                text: cursorTitle.shownTitle
                color: Theme.textPrimary
                font.pixelSize: 13
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
        }
    }

    // ─────────────────────────────────────────────────────────────────────────
    // Mood selection overlay — shown on startup, dismissed after mood chosen
    // ─────────────────────────────────────────────────────────────────────────
    Rectangle {
        id: moodOverlay
        anchors.fill: parent
        color: Theme.bgWindow
        visible: true
        z: 10

        // Single entry point for both the mouse and the pad — this screen is
        // the first thing shown, so the controller has to get past it too.
        function chooseMood(index) {
            moodOverlay.visible = false
            root.focusedMood = -1
            root.api.initialize(index)
        }

        // Subtle background gradient
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                orientation: Gradient.Vertical
                GradientStop { position: 0.0; color: Theme.bgSunken }
                GradientStop { position: 1.0; color: Theme.bgWindow }
            }
        }

        ColumnLayout {
            anchors.centerIn: parent
            spacing: 60

            // Title block
            ColumnLayout {
                Layout.alignment: Qt.AlignHCenter
                spacing: 10

                Text {
                    text: "VORTEX"
                    color: Theme.textPrimary
                    font.pixelSize: 72; font.bold: true; font.letterSpacing: 8
                    Layout.alignment: Qt.AlignHCenter
                }
                Text {
                    text: "select your mood to begin"
                    color: Theme.textFaint
                    font.pixelSize: 16; font.letterSpacing: 3
                    Layout.alignment: Qt.AlignHCenter
                }
            }

            // Mood cards
            Row {
                spacing: 30
                Layout.alignment: Qt.AlignHCenter

                // Neutral card — first, and the default. Applies no mood
                // weighting at all; recommendations come purely from play
                // history, playtime and favourites.
                MoodCard {
                    moodIndex: 3
                    label: "Neutral"
                    icon: "🎯"
                    description: "just my history\nno mood filter"
                    accentColor: Theme.moodNeutral
                    onSelected: function(idx) { moodOverlay.chooseMood(idx) }
                }

                // Relaxed card
                MoodCard {
                    moodIndex: 0
                    label: "Relaxed"
                    icon: "🌿"
                    description: "casual play\nno pressure"
                    accentColor: Theme.moodRelaxed
                    onSelected: function(idx) { moodOverlay.chooseMood(idx) }
                }

                // Competitive card
                MoodCard {
                    moodIndex: 1
                    label: "Competitive"
                    icon: "⚔️"
                    description: "ranked matches\nhigh performance"
                    accentColor: Theme.moodCompetitive
                    onSelected: function(idx) { moodOverlay.chooseMood(idx) }
                }

                // Immersive card
                MoodCard {
                    moodIndex: 2
                    label: "Immersive"
                    icon: "🌌"
                    description: "story & exploration\nlose yourself"
                    accentColor: Theme.moodImmersive
                    onSelected: function(idx) { moodOverlay.chooseMood(idx) }
                }
            }
        }
    }

    // ─────────────────────────────────────────────────────────────────────────
    // MoodCard component (inline)
    // ─────────────────────────────────────────────────────────────────────────
    component MoodCard: Rectangle {
        id: moodCard

        required property int    moodIndex
        required property string label
        required property string icon
        required property string description
        required property color  accentColor

        signal selected(int idx)

        readonly property bool highlighted:
            (moodHover.containsMouse && root.mouseInControl)
            || (moodCard.moodIndex === root.focusedMood && root.padInControl)

        width: 240; height: 320; radius: 16
        color: moodCard.highlighted ? Qt.rgba(
            Qt.color(accentColor).r,
            Qt.color(accentColor).g,
            Qt.color(accentColor).b, 0.12) : Theme.bgPanel
        border.color: moodCard.highlighted ? accentColor : Theme.borderQuiet
        border.width: moodCard.highlighted ? 2 : 1

        Behavior on color  { ColorAnimation { duration: 200 } }
        Behavior on border.color { ColorAnimation { duration: 200 } }

        scale: moodCard.highlighted ? 1.04 : 1.0
        Behavior on scale { NumberAnimation { duration: 200; easing.type: Easing.OutQuart } }

        ColumnLayout {
            anchors.centerIn: parent
            spacing: 20

            Text {
                text: moodCard.icon
                font.pixelSize: 52
                Layout.alignment: Qt.AlignHCenter
            }

            Text {
                text: moodCard.label.toUpperCase()
                color: moodCard.highlighted ? moodCard.accentColor : Theme.textPrimary
                font.pixelSize: 22; font.bold: true; font.letterSpacing: 2
                Layout.alignment: Qt.AlignHCenter
                Behavior on color { ColorAnimation { duration: 200 } }
            }

            Text {
                text: moodCard.description
                color: Theme.textFaint
                font.pixelSize: 13
                horizontalAlignment: Text.AlignHCenter
                Layout.alignment: Qt.AlignHCenter
            }
        }

        MouseArea {
            id: moodHover
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: moodCard.selected(moodCard.moodIndex)
        }
    }
}
