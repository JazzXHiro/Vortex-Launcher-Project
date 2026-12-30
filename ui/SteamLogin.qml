pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtWebEngine
import Vortex

// The one-time Steam sign-in behind the Library's NOT INSTALLED toggle.
//
// Steam keeps no list of what an account owns on disk; the Web API has one,
// and Steam's own store pages reach it through the store's API proxy with a
// signed-in session's cookies. This is that session: the player signs in on
// Steam's real login page, Steam Guard and all, and Vortex never sees the
// password. The session's cookies stay in a WebEngine profile of their own
// per Steam account -- not YouTubePlayer's off-the-record one -- and only the
// lists read with them (owned games, the family's shared ones) are handed to
// the bridge.
//
// Chromium is heavy, so neither view exists until it is needed: the login
// page while its popup is up, the library read for the seconds it takes.
Item {
    id: steam

    property var api: vortexApi

    // One persistent profile per Steam account, by storage name: the bridge
    // says which account's session to use (VortexBridge::m_steamSessions), so
    // switching accounts in Steam never signs another one out. A profile is
    // passed to the bridge on sign-out, which clears its cookies from C++ (the
    // QML profile has no cookie API of its own). Each is taken once its
    // prototype is complete, so it is built with the storage settings below.
    property var profiles: ({})
    function profileFor(name) {
        if (!name)
            return null
        let entry = steam.profiles[name]
        if (!entry) {
            const prototype = profilePrototype.createObject(steam, { storageName: name })
            entry = { prototype: prototype, profile: prototype.instance() }
            steam.profiles[name] = entry
        }
        return entry.profile
    }

    Component {
        id: profilePrototype
        WebEngineProfilePrototype {
            // Steam's session cookie can be a session-only one; without this it
            // would be dropped at exit and the sign-in would not be one-time.
            persistentCookiesPolicy: WebEngineProfile.ForcePersistentCookies
            httpCacheType: WebEngineProfile.MemoryHttpCache
        }
    }

    // The profile the popup signs in with, fixed while it is open.
    property string loginProfile: ""

    function signIn() {
        if (!steam.api)
            return
        steam.loginProfile = steam.api.steamLoginProfileName
        loginPopup.open()
    }

    function signOut() {
        if (steam.api)
            steam.api.signOutSteam(steam.profileFor(steam.api.steamLoginProfileName))
    }

    // Reads the library through the session in profile `name` and passes it
    // on. One at a time; a request for another profile meanwhile runs next.
    property string fetchProfile: ""
    property string queuedProfile: ""
    function refresh(name) {
        if (!name)
            return
        if (tokenFetch.active) {
            if (name !== steam.fetchProfile)
                steam.queuedProfile = name
            return
        }
        steam.fetchProfile = name
        steam.fetchStage = 0
        tokenFetch.active = true
    }

    Connections {
        target: steam.api
        function onSteamTokenWanted(profileName) { steam.refresh(profileName) }
    }

    // The owned list is read as soon as this exists, ahead of the mood picker
    // and the scan. The bridge asks only when there is a live sign-in.
    Component.onCompleted: if (steam.api) steam.api.ownedStartupRefresh()

    // ── Library read ────────────────────────────────────────────────────────
    // What the account owns, and what its Steam Family lends it. This used to
    // be a Web API token read from /pointssummary/ajaxgetasyncconfig and
    // handed to the bridge for api.steampowered.com, but Steam has taken the
    // token out of its pages (that address now answers with an account page),
    // which read as "no session" and signed everyone out. Steam's own pages
    // call the Web API through the store's /um/ proxy instead, authorised by
    // the session's cookies; so does this. The hidden view loads a store page,
    // as a person would -- which also renews the short-lived session cookie
    // through login.steampowered.com while the longer sign-in holds -- reads
    // who it is signed in as from #application_config's data-userinfo, and
    // asks the proxy from inside the page. The proxy speaks protobuf; the few
    // fields needed are encoded and decoded by hand below. Not signed in: one
    // reload, then it counts as signed out.
    readonly property url storeUrl: "https://store.steampowered.com/"
    // 0: first load; 1: the reload.
    property int fetchStage: 0

    // Runs in the page and starts the read; the answer lands in
    // window.__vortexSteam as JSON { signedIn: "yes" | "no" | "unknown",
    // steamid, owned: { ok, games | error }, family: { ok, inGroup, apps | error } }.
    //
    // Protobuf fields (steammessages_player / _familygroups):
    //   Player.GetOwnedGames      in:  1 steamid, 2 include_appinfo, 3 include_played_free_games,
    //                                  5 include_free_sub, 6 skip_unvetted_apps (defaults to true)
    //                             Free-to-play games added to the library but never
    //                             played only come back with 5 on and 6 off.
    //                             out: 2 games { 1 appid, 2 name, 4 playtime_forever, 11 rtime_last_played }
    //   FamilyGroups.GetFamilyGroupForUser in: 1 steamid (fixed64)   out: 1 family_groupid
    //   FamilyGroups.GetSharedLibraryApps  in: 1 family_groupid (fixed64)
    //                             out: 1 apps { 1 appid, 2 owner_steamids (fixed64), 6 name,
    //                                           10 exclude_reason, 12 rt_last_played, 13 rt_playtime }
    //   StoreBrowse.GetItems      in:  1 ids { 1 appid }, 2 context { 1 language, 3 country_code }
    //                             out: 1 store_items { 2 id, 3 success, 6 name, 9 appid,
    //                                                  10 type (0 game, absent = game, 4 DLC, ...) }
    //   /dynamicstore/userdata/   JSON; rgOwnedApps: every appid the account holds
    readonly property string readLibraryScript: "(function() {"
        + " window.__vortexSteam = '';"
        + " function done(answer) { window.__vortexSteam = JSON.stringify(answer); }"
        + " var el = document.getElementById('application_config');"
        + " var info = null;"
        + " try { info = el ? JSON.parse(el.getAttribute('data-userinfo') || 'null') : null; } catch (e) {}"
        + " if (!info) { done({ signedIn: 'unknown' }); return 'started'; }"
        + " if (!info.logged_in || !info.steamid) { done({ signedIn: 'no' }); return 'started'; }"
        + " var me = String(info.steamid);"
        + " var t0 = performance.now(), timing = {};"
        + " function mark(step) { timing[step] = Math.round(performance.now() - t0); }"
        + " function varint(n) { n = BigInt(n); var out = []; while (n >= 128n) { out.push(Number(n & 127n) | 128); n >>= 7n; } out.push(Number(n)); return out; }"
        + " function fixed64(n) { n = BigInt(n); var out = []; for (var k = 0; k < 8; ++k) { out.push(Number(n & 255n)); n >>= 8n; } return out; }"
        + " function readVarint(b, p) { var r = 0n, sh = 0n; for (;;) { var x = b[p.i++]; r |= BigInt(x & 127) << sh; if (!(x & 128)) break; sh += 7n; } return r; }"
        + " function decode(b, start, end) { var p = { i: start }, f = [];"
        + "   while (p.i < end) { var tag = Number(readVarint(b, p)), n = tag >> 3, w = tag & 7, v = null;"
        + "     if (w === 0) v = readVarint(b, p);"
        + "     else if (w === 2) { var len = Number(readVarint(b, p)); v = b.subarray(p.i, p.i + len); p.i += len; }"
        + "     else if (w === 5) { p.i += 4; }"
        + "     else if (w === 1) { var q = 0n; for (var k = 7; k >= 0; --k) q = (q << 8n) | BigInt(b[p.i + k]); v = q; p.i += 8; }"
        + "     else throw new Error('wire type ' + w);"
        + "     f.push([n, w, v]); } return f; }"
        + " var utf8 = new TextDecoder('utf-8');"
        + " function call(method, bytes) {"
        + "   var input = encodeURIComponent(btoa(String.fromCharCode.apply(null, bytes)));"
        + "   return fetch('/um/' + method + '/?origin=' + encodeURIComponent(location.origin) + '&input_protobuf_encoded=' + input,"
        + "                { credentials: 'include' })"
        + "     .then(function(r) {"
        + "       var eresult = r.headers.get('x-eresult');"
        + "       if (r.status !== 200 || (eresult && eresult !== '1'))"
        + "         throw new Error(method + ': HTTP ' + r.status + ', eresult ' + eresult);"
        + "       return r.arrayBuffer(); })"
        + "     .then(function(ab) { var b = new Uint8Array(ab); return decode(b, 0, b.length); }); }"
        + " function failed(e) { return { ok: false, error: e && e.message ? e.message : 'could not reach Steam' }; }"
        + " function isTool(name) { var l = name.toLowerCase(); return l.indexOf('proton') >= 0 || l.indexOf('runtime') >= 0 || l.indexOf('steamworks') >= 0; }"
        + " function byName(a, b) { return a.name === b.name ? a.appid - b.appid : (a.name < b.name ? -1 : 1); }"
        + " var owned = call('Player/GetOwnedGames', [8].concat(varint(me), [16, 1, 24, 1, 40, 1, 48, 0])).then(function(top) {"
        + "   var games = [], tools = [];"
        + "   top.forEach(function(t) { if (t[0] !== 2 || t[1] !== 2) return;"
        + "     var g = { appid: 0, name: '', playtimeMinutes: 0, lastPlayed: 0 };"
        + "     decode(t[2], 0, t[2].length).forEach(function(u) {"
        + "       if (u[0] === 1 && u[1] === 0) g.appid = Number(u[2]);"
        + "       else if (u[0] === 2 && u[1] === 2) g.name = utf8.decode(u[2]);"
        + "       else if (u[0] === 4 && u[1] === 0) g.playtimeMinutes = Number(u[2]);"
        + "       else if (u[0] === 11 && u[1] === 0) g.lastPlayed = Number(u[2]); });"
        + "     if (g.appid > 0 && g.name && isTool(g.name)) tools.push(g.name);"
        + "     else if (g.appid > 0 && g.name) games.push(g); });"
        + "   games.sort(byName);"
        + "   mark('GetOwnedGames');"
        + "   return { ok: true, games: games, tools: tools }; }, failed);"
        + " var family = call('FamilyGroups/GetFamilyGroupForUser', [9].concat(fixed64(me))).then(function(top) {"
        + "   var gid = 0n; top.forEach(function(t) { if (t[0] === 1 && t[1] === 0) gid = t[2]; });"
        + "   if (gid === 0n) return { ok: true, inGroup: false, apps: [] };"
        + "   return call('FamilyGroups/GetSharedLibraryApps', [9].concat(fixed64(gid))).then(function(top2) {"
        + "     var apps = [];"
        + "     top2.forEach(function(t) { if (t[0] !== 1 || t[1] !== 2) return;"
        + "       var a = { appid: 0, name: '', ownerIds: [], playtimeMinutes: 0, lastPlayed: 0 }, excluded = false;"
        + "       decode(t[2], 0, t[2].length).forEach(function(u) {"
        + "         if (u[0] === 1 && u[1] === 0) a.appid = Number(u[2]);"
        + "         else if (u[0] === 2 && u[1] === 1) a.ownerIds.push(String(u[2]));"
        + "         else if (u[0] === 6 && u[1] === 2) a.name = utf8.decode(u[2]);"
        + "         else if (u[0] === 10 && u[1] === 0) excluded = u[2] !== 0n;"
        + "         else if (u[0] === 12 && u[1] === 0) a.lastPlayed = Number(u[2]);"
        + "         else if (u[0] === 13 && u[1] === 0) a.playtimeMinutes = Number(u[2]); });"
        + "       if (a.appid > 0 && a.name && a.ownerIds.length && !excluded"
        + "           && a.ownerIds.indexOf(me) < 0 && !isTool(a.name)) apps.push(a); });"
        + "     apps.sort(byName);"
        + "     return { ok: true, inGroup: true, apps: apps }; }); }).catch(failed);"
        // GetOwnedGames still leaves out some free licenses (Path of Exile 2
        // added with Add to Library). The store's own library list -- what
        // marks a store page In Library -- has every app the account holds,
        // by appid only: the ones GetOwnedGames missed are looked up by
        // StoreBrowse.GetItems and kept when the store calls them a game.
        + " var typeNames = ['game', 'demo', 'mod', 'movie', 'DLC', 'guide', 'software', 'video', 'series', 'episode', 'hardware', 'music', 'beta', 'tool', 'advertising'];"
        + " function ascii(s) { var o = []; for (var k = 0; k < s.length; ++k) o.push(s.charCodeAt(k) & 127); return o; }"
        + " function storeItems(ids) {"
        + "   var chunks = []; for (var k = 0; k < ids.length; k += 100) chunks.push(ids.slice(k, k + 100));"
        + "   return Promise.all(chunks.map(function(c) {"
        + "     var bytes = [];"
        + "     c.forEach(function(id) { var inner = [8].concat(varint(id)); bytes.push(10, inner.length); Array.prototype.push.apply(bytes, inner); });"
        + "     var ctx = [10, 7].concat(ascii('english'));"
        + "     if (info.country_code) { var cc = ascii(String(info.country_code)); ctx = ctx.concat([26, cc.length], cc); }"
        + "     bytes.push(18, ctx.length); Array.prototype.push.apply(bytes, ctx);"
        + "     return call('StoreBrowse/GetItems', bytes).then(function(top) {"
        + "       var items = [];"
        + "       top.forEach(function(t) { if (t[0] !== 1 || t[1] !== 2) return;"
        + "         var it = { appid: 0, id: 0, name: '', type: 0, success: 0 };"
        + "         decode(t[2], 0, t[2].length).forEach(function(u) {"
        + "           if (u[0] === 2 && u[1] === 0) it.id = Number(u[2]);"
        + "           else if (u[0] === 3 && u[1] === 0) it.success = Number(u[2]);"
        + "           else if (u[0] === 6 && u[1] === 2) it.name = utf8.decode(u[2]);"
        + "           else if (u[0] === 9 && u[1] === 0) it.appid = Number(u[2]);"
        + "           else if (u[0] === 10 && u[1] === 0) it.type = Number(u[2]); });"
        + "         if (!it.appid) it.appid = it.id;"
        + "         items.push(it); });"
        + "       return items; }); }))"
        + "   .then(function(lists) { return [].concat.apply([], lists); }); }"
        + " var library = fetch('/dynamicstore/userdata/?t=' + Date.now(), { credentials: 'include' })"
        + "   .then(function(r) { if (r.status !== 200) throw new Error('library list: HTTP ' + r.status); return r.json(); })"
        + "   .then(function(j) { mark('library list'); return j; })"
        + "   .catch(function(e) { return { error: e && e.message ? e.message : 'library list failed' }; });"
        + " var ownedAll = Promise.all([owned, library]).then(function(r) {"
        + "   var o = r[0], lib = r[1];"
        + "   if (!o.ok) return o;"
        + "   if (!lib || !Array.isArray(lib.rgOwnedApps)) { o.library = { ok: false, error: (lib && lib.error) || 'no rgOwnedApps in the library list' }; return o; }"
        + "   var have = {}; o.games.forEach(function(g) { have[g.appid] = true; });"
        + "   var extra = lib.rgOwnedApps.map(Number).filter(function(id) { return id > 0 && !have[id]; });"
        + "   o.library = { ok: true, total: lib.rgOwnedApps.length, checked: extra.length, added: [], dropped: [], unknown: [], counts: {} };"
        + "   if (!extra.length) return o;"
        + "   return storeItems(extra).then(function(items) {"
        + "     mark('StoreBrowse.GetItems'); var seen = {};"
        + "     items.forEach(function(it) { seen[it.appid] = true;"
        + "       var kind = it.success !== 1 || !it.name ? 'no store data' : (it.type === 0 ? '' : (typeNames[it.type] || ('type ' + it.type)));"
        + "       if (!kind && isTool(it.name)) kind = 'tool';"
        + "       if (kind) { o.library.counts[kind] = (o.library.counts[kind] || 0) + 1;"
        + "         if (kind === 'no store data') o.library.unknown.push(it.appid);"
        + "         else if (kind !== 'DLC' && kind !== 'music') o.library.dropped.push(it.name + ' -- ' + kind);"
        + "         return; }"
        + "       o.games.push({ appid: it.appid, name: it.name, playtimeMinutes: 0, lastPlayed: 0, fromLibrary: true }); });"
        + "     extra.forEach(function(id) { if (!seen[id]) { o.library.counts['no store data'] = (o.library.counts['no store data'] || 0) + 1; o.library.unknown.push(id); } });"
        + "     o.games.sort(byName); return o; },"
        + "   function(e) { o.library.ok = false; o.library.error = e && e.message ? e.message : 'store lookup failed'; return o; }); });"
        + " Promise.all([ownedAll, family]).then(function(r) {"
        + "   var o = r[0], f = r[1];"
        // A family member's game the store also lists is the family's, not owned.
        + "   if (o.ok && f.ok && f.apps.length) { var shared = {}; f.apps.forEach(function(a) { shared[a.appid] = true; });"
        + "     o.games = o.games.filter(function(g) { if (g.fromLibrary && shared[g.appid]) { o.library.counts['family-shared'] = (o.library.counts['family-shared'] || 0) + 1; return false; } return true; }); }"
        + "   if (o.ok && o.library) o.games.forEach(function(g) { if (g.fromLibrary) o.library.added.push(g.name); });"
        + "   mark('all'); if (o.ok) o.timing = timing;"
        + "   done({ signedIn: 'yes', steamid: me, owned: o, family: f }); });"
        + " return 'started';"
        + " })()"

    function endFetch(outcome) {
        if (steam.api)
            steam.api.steamOwnedReadFinished(outcome)
        // Not torn down from inside the view's own signal.
        Qt.callLater(function() {
            tokenFetch.active = false
            const next = steam.queuedProfile
            steam.queuedProfile = ""
            if (next && next !== steam.fetchProfile)
                steam.refresh(next)
        })
    }

    // The page's answer (readLibraryScript's JSON), or null when it never loaded.
    function pageAnswered(view, result) {
        if (!steam.api || result === null) {
            steam.endFetch("no answer from Steam's store page (offline, Steam down or timed out) -- cached list kept")
            return      // offline or Steam down: keep the cached list as it is
        }
        let answer = { signedIn: "unknown" }
        try { answer = JSON.parse(String(result)) } catch (e) {}

        if (answer.signedIn === "yes") {
            steam.api.setSteamPageResult(String(answer.steamid),
                                         { owned: answer.owned, family: answer.family },
                                         steam.profileFor(steam.fetchProfile))
            steam.endFetch("Steam answered")
            return
        }
        steam.api.logSteam("Store page " + (answer.signedIn === "no" ? "is not signed in" : "has no account info")
                           + " (load " + (steam.fetchStage + 1) + ")")
        if (steam.fetchStage === 0) {
            steam.fetchStage = 1
            view.reload()
            return
        }
        // Signed out for certain only when the page says so; a page without
        // account info says nothing either way.
        if (answer.signedIn === "no")
            steam.api.setSteamPageResult("", {}, steam.profileFor(steam.fetchProfile))
        steam.endFetch(answer.signedIn === "no" ? "the store page is signed out"
                                                : "the store page had no account info -- cached list kept")
    }

    Loader {
        id: tokenFetch
        active: false
        sourceComponent: WebEngineView {
            id: fetchView
            visible: false
            width: 1; height: 1
            profile: steam.profileFor(steam.fetchProfile)
            url: steam.storeUrl

            // A renewal runs through login.steampowered.com; hosts only go to the log.
            onUrlChanged: {
                const host = steam.hostOf(fetchView.url)
                if (steam.api && host !== "store.steampowered.com")
                    steam.api.logSteam("Store page load passed through " + host)
            }

            onLoadingChanged: (info) => {
                if (info.status === WebEngineLoadingInfo.LoadSucceededStatus) {
                    // Only the store itself answers; a hop through the renewal
                    // is not the end of the load.
                    if (steam.hostOf(fetchView.url) === "store.steampowered.com") {
                        fetchView.runJavaScript(steam.readLibraryScript)
                        answerPoll.restart()
                    }
                } else if (info.status === WebEngineLoadingInfo.LoadFailedStatus) {
                    answerPoll.stop()
                    steam.pageAnswered(fetchView, null)
                }
            }
            onRenderProcessTerminated: {
                answerPoll.stop()
                steam.pageAnswered(fetchView, null)
            }

            // The read inside the page is asynchronous; its answer is picked up here.
            Timer {
                id: answerPoll
                interval: 250
                repeat: true
                onTriggered: fetchView.runJavaScript("window.__vortexSteam || ''", function(result) {
                    if (!answerPoll.running || !result)
                        return
                    answerPoll.stop()
                    steam.pageAnswered(fetchView, result)
                })
            }

            // A load or read that never settles counts as no answer.
            Timer {
                running: true
                interval: 90000
                onTriggered: {
                    answerPoll.stop()
                    if (steam.api)
                        steam.api.logSteam("Steam library read timed out")
                    steam.pageAnswered(fetchView, null)
                }
            }
        }
    }

    // ── Login page ──────────────────────────────────────────────────────────
    // Only Steam's own sites load in here; a link anywhere else goes to the
    // browser, so the window can never turn into a general-purpose one.
    function hostOf(address) {
        const match = /^https?:\/\/([^\/?#:]+)/.exec(String(address))
        return match ? match[1].toLowerCase() : ""
    }
    function pathOf(address) {
        const match = /^https?:\/\/[^\/?#]+(\/[^?#]*)?/.exec(String(address))
        return match && match[1] ? match[1] : "/"
    }
    function isSteamHost(host) {
        return host === "steampowered.com" || host.endsWith(".steampowered.com")
            || host === "steamcommunity.com" || host.endsWith(".steamcommunity.com")
            || host.endsWith(".steamstatic.com")
    }

    Popup {
        id: loginPopup
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(560, (parent ? parent.width : 560) - 80)
        height: Math.min(780, (parent ? parent.height : 780) - 80)
        // Above Settings, which is where this is usually opened from.
        z: 100
        modal: true
        dim: true
        padding: 0
        closePolicy: Popup.CloseOnEscape

        Overlay.modal: Rectangle { color: Theme.scrim }

        background: Rectangle {
            color: Theme.bgPop
            radius: 14
            border.color: Theme.popBorder
            border.width: 1
        }

        contentItem: Item {
            // Where the page is, always visible, so the player can see they
            // are typing into Steam and nowhere else.
            Rectangle {
                id: addressBar
                anchors { left: parent.left; right: parent.right; top: parent.top }
                height: 60
                radius: 14
                color: Theme.bgPop

                // Squares off the bottom corners against the page.
                Rectangle {
                    anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                    height: parent.radius
                    color: parent.color
                }

                Image {
                    id: steamMark
                    anchors { left: parent.left; leftMargin: 16; verticalCenter: parent.verticalCenter }
                    source: "assets/steam.png"
                    sourceSize.width: 20; sourceSize.height: 20
                    width: 20; height: 20
                    smooth: true
                }

                Text {
                    id: heading
                    anchors { left: steamMark.right; leftMargin: 12; verticalCenter: parent.verticalCenter }
                    text: "Sign in to Steam"
                    color: Theme.textPrimary
                    font.pixelSize: 18; font.weight: Font.Bold
                }
                Text {
                    anchors {
                        left: heading.right; leftMargin: 14
                        right: closeButton.left; rightMargin: 10
                        baseline: heading.baseline
                    }
                    text: loginLoader.item
                          ? ((String(loginLoader.item.url).startsWith("https://") ? "\u{1F512} " : "")
                             + steam.hostOf(loginLoader.item.url))
                          : ""
                    color: Theme.textSecondary
                    font.pixelSize: 14
                    elide: Text.ElideRight
                }

                RoundButton {
                    id: closeButton
                    anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    icon: "close"
                    label: "Close"
                    quiet: true
                    onClicked: loginPopup.close()
                }
            }

            Loader {
                id: loginLoader
                anchors {
                    left: parent.left; right: parent.right
                    top: addressBar.bottom; bottom: parent.bottom
                    margins: 1
                }
                active: loginPopup.visible
                sourceComponent: WebEngineView {
                    id: loginView
                    profile: steam.profileFor(steam.loginProfile)
                    backgroundColor: Theme.steamBg
                    url: "https://store.steampowered.com/login/"

                    // Steam leaves the login page once the session is up.
                    onUrlChanged: {
                        if (steam.hostOf(loginView.url) === "store.steampowered.com"
                                && !steam.pathOf(loginView.url).startsWith("/login")) {
                            loginPopup.close()
                            steam.refresh(steam.loginProfile)
                        }
                    }

                    onNavigationRequested: (request) => {
                        if (request.isMainFrame && !steam.isSteamHost(steam.hostOf(request.url))) {
                            request.reject()
                            Qt.openUrlExternally(request.url)
                        }
                    }
                    onNewWindowRequested: (request) => Qt.openUrlExternally(request.requestedUrl)
                }
            }

            Text {
                anchors.centerIn: loginLoader
                visible: !!loginLoader.item && loginLoader.item.loading
                         && loginLoader.item.loadProgress < 60
                text: "Loading Steam…"
                color: Theme.textMuted
                font.pixelSize: 14
            }
        }
    }
}
