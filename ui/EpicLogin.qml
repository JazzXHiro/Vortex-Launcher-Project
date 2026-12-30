pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtWebEngine
import Vortex

// The one-time Epic Games sign-in, SteamLogin.qml's counterpart.
//
// The player signs in on Epic's real login page, captcha and two-factor and
// all, and Vortex never sees the password. Once the session is up, Epic's
// redirect endpoint answers with a one-use authorizationCode for the Epic
// launcher's client -- the code Legendary signs in with -- and that code alone
// is handed to the bridge (api.setEpicAuthCode), which passes it straight to
// `legendary auth --code` and registers it with the log redactor first.
//
// The session's cookies stay in a WebEngine profile of their own, so when
// Legendary's stored session runs out the bridge asks for a fresh code
// (epicCodeWanted) and it is read silently, without the popup, as long as the
// web session is still good.
//
// Everything this popup does is logged under [EpicAuth] through api.logEpic --
// never a URL with a code in it, never the code.
Item {
    id: epic

    property var api: vortexApi

    property var profile: null
    Component.onCompleted: {
        epic.profile = epicProfile.instance()
        // Google's sign-in page asks, unprompted, whether a passkey could be
        // offered ("conditional" WebAuthn). Chrome answers that silently in
        // its autofill; Qt's engine has no such UI and hands it to Windows,
        // which throws its full "Choose a passkey" dialog at every sign-in,
        // passkey or not. Saying conditional mediation is unavailable makes
        // the page skip the probe. An explicit "use a passkey" still works.
        const probe = WebEngine.script()
        probe.name = "vortex-no-conditional-passkey"
        probe.injectionPoint = WebEngineScript.DocumentCreation
        probe.worldId = WebEngineScript.MainWorld
        probe.runsOnSubFrames = true
        probe.sourceCode =
            "(function() {" +
            "  if (window.PublicKeyCredential) {" +
            "    window.PublicKeyCredential.isConditionalMediationAvailable =" +
            "      function() { return Promise.resolve(false); };" +
            "  }" +
            "  var c = navigator.credentials;" +
            "  if (c && c.get) {" +
            "    var get = c.get.bind(c);" +
            "    c.get = function(options) {" +
            "      if (options && options.mediation === 'conditional')" +
            "        return Promise.reject(new DOMException('conditional mediation unavailable', 'NotAllowedError'));" +
            "      return get(options);" +
            "    };" +
            "  }" +
            "})();"
        epic.profile.userScripts.insert(probe)
        epic.log("sign-in profile: background passkey checks turned off")
    }

    readonly property string clientId: "34a02cf8f4414e29b15921876da36f9a"
    readonly property string redirectUrl:
        "https://www.epicgames.com/id/api/redirect?clientId=" + epic.clientId + "&responseType=code"
    readonly property string loginUrl:
        "https://www.epicgames.com/id/login?redirectUrl=" + encodeURIComponent(epic.redirectUrl)

    function log(message) {
        if (epic.api) epic.api.logEpic("EpicAuth", message)
    }

    function signIn() {
        epic.log("sign-in popup opened")
        loginPopup.open()
    }

    function signOut() {
        if (epic.api)
            epic.api.signOutEpic(epic.profile)
    }

    // Reads a fresh code from the session without showing anything.
    function refresh() {
        if (!codeFetch.active) {
            epic.log("reading a fresh authorization code from the saved web session")
            codeFetch.active = true
        }
    }

    WebEngineProfilePrototype {
        id: epicProfile
        storageName: "VortexEpic"
        persistentCookiesPolicy: WebEngineProfile.ForcePersistentCookies
        httpCacheType: WebEngineProfile.MemoryHttpCache
    }

    Connections {
        target: epic.api
        function onEpicCodeWanted() { epic.refresh() }
    }

    // The redirect page's body: {"redirectUrl": ..., "authorizationCode": "…",
    // "sid": null} when signed in, authorizationCode null when not.
    function codeFrom(text) {
        try {
            const reply = JSON.parse(text)
            return (reply && reply.authorizationCode) ? String(reply.authorizationCode) : ""
        } catch (e) {
            return ""
        }
    }

    function hostOf(address) {
        const match = /^https?:\/\/([^\/?#:]+)/.exec(String(address))
        return match ? match[1].toLowerCase() : ""
    }
    function pathOf(address) {
        const match = /^https?:\/\/[^\/?#]+(\/[^?#]*)?/.exec(String(address))
        return match && match[1] ? match[1] : "/"
    }
    // Epic's own sites, and the accounts Epic lets you sign in with. Anything
    // else opens in the browser, so the window never becomes a general one.
    // Google does not allow its sign-in inside apps' embedded browsers (its
    // "This browser or app may not be secure" page) -- deliberately, so it is
    // not worked around. Google sign-in finishes in the player's own browser
    // instead, the way the Epic Games Launcher's own fallback and Legendary
    // do it, and the code Epic shows there is pasted back here.
    function isBrowserOnlyHost(host) {
        return /(^|\.)accounts\.google\.[a-z.]+$/.test(host)
            || host === "accounts.youtube.com"
    }

    // Opens Epic's sign-in in the default browser and turns the popup into
    // the paste-the-code step.
    function continueInBrowser(why) {
        epic.log("continuing in the browser: " + why)
        childLoader.active = false
        pasteBar.reason = why
        pasteBar.open = true
        if (epic.api)
            epic.api.watchClipboardForEpicCode(true)
        Qt.openUrlExternally(epic.loginUrl)
        Qt.callLater(function() { pasteField.forceActiveFocus() })
    }

    function isAllowedHost(host) {
        const allowed = ["epicgames.com", "unrealengine.com", "hcaptcha.com",
                         "facebook.com", "appleid.apple.com", "apple.com",
                         "login.live.com", "login.microsoftonline.com", "steamcommunity.com",
                         "my.account.sony.com", "ca.account.sony.com", "accounts.nintendo.com",
                         "id.lego.com"]
        for (let i = 0; i < allowed.length; ++i) {
            const a = allowed[i]
            if (host === a || host.endsWith("." + a))
                return true
        }
        return false
    }
    // Main-frame navigations in the sign-in views. A sign-in hops across many
    // hosts by redirect and form post -- Google alone through
    // accounts.google.<country> and accounts.youtube.com -- and every hop has
    // to stay here, or the session (and the code at the end of it) finishes in
    // the browser instead. Only a link the player clicks to a site that is not
    // part of signing in goes out to the browser.
    function filterNavigation(request) {
        if (!request.isMainFrame)
            return
        const host = epic.hostOf(request.url)
        if (epic.isBrowserOnlyHost(host)) {
            request.reject()
            epic.continueInBrowser("google")
            return
        }
        if (epic.isAllowedHost(host))
            return
        if (request.navigationType === WebEngineNavigationRequest.LinkClickedNavigation) {
            epic.log("link to " + host + " opened in the browser")
            request.reject()
            Qt.openUrlExternally(request.url)
            return
        }
        epic.log("sign-in passed through " + host)
    }

    // A sign-in view finished loading: on Epic's redirect page, read the code
    // off it and hand it over; with no code, start the sign-in again.
    function takeCode(view, info) {
        if (info.status !== WebEngineLoadingInfo.LoadSucceededStatus
                || !epic.isRedirectPage(view.url))
            return
        view.runJavaScript("document.body ? document.body.innerText : ''", function(text) {
            const code = epic.codeFrom(text)
            if (code === "") {
                epic.log("reached Epic's redirect page without a code -- back to the login page")
                childLoader.active = false
                if (loginLoader.item)
                    loginLoader.item.url = epic.loginUrl
                return
            }
            epic.log("signed in on the web -- handing the code to Vortex")
            loginPopup.handedOver = true
            loginPopup.close()
            if (epic.api)
                epic.api.setEpicAuthCode(code)
        })
    }

    function isRedirectPage(address) {
        return epic.hostOf(address) === "www.epicgames.com"
            && epic.pathOf(address) === "/id/api/redirect"
    }

    // The fallback's input: the bare code, or the redirect page's JSON.
    // The code alone, quoted or not, or the whole redirect page as a browser
    // copies it (Brave and Chrome put "Pretty-print" above the JSON).
    function submitPasted(text) {
        const raw = String(text || "")
        let code = ""
        const keyed = /"authorizationCode"\s*:\s*"([0-9a-fA-F]{20,})"/.exec(raw)
        if (keyed)
            code = keyed[1]
        else {
            const bare = raw.trim().replace(/^"+|"+$/g, "")
            if (/^[0-9a-fA-F]{20,}$/.test(bare))
                code = bare
        }
        if (code === "") {
            epic.log("pasted text is not an authorization code -- ignored")
            pasteField.text = ""
            pasteField.placeholderText = "That isn't a code -- copy authorizationCode's value"
            return
        }
        epic.log("code pasted by hand (" + code.length + " chars) -- handing it to Vortex")
        pasteField.text = ""
        pasteBar.open = false
        loginPopup.handedOver = true
        loginPopup.close()
        if (epic.api)
            epic.api.setEpicAuthCode(code)
    }

    // ── Silent code fetch ──────────────────────────────────────────────────
    function finishFetch(text, why) {
        Qt.callLater(function() { codeFetch.active = false })
        if (!epic.api)
            return
        if (text === null) {
            epic.log("code fetch failed (" + why + ") -- keeping the current state")
            return
        }
        const code = epic.codeFrom(text)
        epic.log(code !== "" ? "the saved web session is good -- got a code"
                             : "the saved web session has no code -- sign-in needed")
        epic.api.setEpicAuthCode(code)
    }

    Loader {
        id: codeFetch
        active: false
        sourceComponent: WebEngineView {
            id: fetchView
            visible: false
            width: 1; height: 1
            profile: epic.profile
            url: epic.redirectUrl

            onLoadingChanged: (info) => {
                if (info.status === WebEngineLoadingInfo.LoadSucceededStatus) {
                    if (epic.isRedirectPage(fetchView.url))
                        fetchView.runJavaScript("document.body ? document.body.innerText : ''",
                                                function(text) { epic.finishFetch(text, "") })
                    else
                        epic.finishFetch("", "")   // sent to a login page: no session
                } else if (info.status === WebEngineLoadingInfo.LoadFailedStatus) {
                    epic.finishFetch(null, "load failed: " + info.errorString)
                }
            }
            onRenderProcessTerminated: epic.finishFetch(null, "web process ended")
        }
    }

    Connections {
        target: epic.api
        // The clipboard watcher took the code: the popup's job is done.
        function onEpicClipboardCodeTaken() {
            loginPopup.handedOver = true
            loginPopup.close()
        }
    }

    // ── Login page ─────────────────────────────────────────────────────────
    Popup {
        id: loginPopup
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(560, (parent ? parent.width : 560) - 80)
        height: Math.min(800, (parent ? parent.height : 800) - 80)
        z: 100
        modal: true
        dim: true
        padding: 0
        closePolicy: Popup.CloseOnEscape

        property bool handedOver: false
        onOpened: loginPopup.handedOver = false
        onClosed: {
            childLoader.active = false
            if (epic.api)
                epic.api.watchClipboardForEpicCode(false)
            pasteBar.open = false
            pasteBar.reason = ""
            if (!loginPopup.handedOver)
                epic.log("sign-in popup closed without signing in")
        }

        Overlay.modal: Rectangle { color: Theme.scrim }

        background: Rectangle {
            color: Theme.bgPop
            radius: 14
            border.color: Theme.popBorder
            border.width: 1
        }

        contentItem: Item {
            Rectangle {
                id: addressBar
                anchors { left: parent.left; right: parent.right; top: parent.top }
                height: 60
                radius: 14
                color: Theme.bgPop

                Rectangle {
                    anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                    height: parent.radius
                    color: parent.color
                }

                Image {
                    id: epicMark
                    anchors { left: parent.left; leftMargin: 16; verticalCenter: parent.verticalCenter }
                    source: "assets/epic.png"
                    sourceSize.width: 22; sourceSize.height: 22
                    width: 22; height: 22
                    smooth: true
                }

                Text {
                    id: heading
                    anchors { left: epicMark.right; leftMargin: 12; verticalCenter: parent.verticalCenter }
                    text: "Sign in to Epic Games"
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
                             + epic.hostOf(loginLoader.item.url))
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

            // Said up front: Vortex signs in as the Epic Games Launcher does,
            // through Legendary, which is not an Epic product.
            Text {
                id: notice
                anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 12 }
                wrapMode: Text.WordWrap
                horizontalAlignment: Text.AlignHCenter
                text: "Vortex signs in the way the Epic Games Launcher does, using the open-source "
                      + "Legendary client. It isn't made or endorsed by Epic Games."
                color: Theme.textMuted
                font.pixelSize: 13
            }

            Loader {
                id: loginLoader
                anchors {
                    left: parent.left; right: parent.right
                    top: addressBar.bottom; bottom: pasteBar.top
                    margins: 1; bottomMargin: 8
                }
                active: loginPopup.visible
                sourceComponent: WebEngineView {
                    id: loginView
                    profile: epic.profile
                    backgroundColor: Theme.epicBg
                    url: epic.loginUrl

                    // Epic sends the browser to the redirect page once the
                    // session is up; its body carries the code.
                    onLoadingChanged: (info) => epic.takeCode(loginView, info)

                    onNavigationRequested: (request) => epic.filterNavigation(request)
                    // Social sign-in (Google, Apple, Xbox ...) opens in a
                    // window of its own that talks back to this page, so it is
                    // opened here, over the page, never in the browser.
                    onNewWindowRequested: (request) => {
                        const host = epic.hostOf(request.requestedUrl)
                        if (epic.isBrowserOnlyHost(host)) {
                            epic.continueInBrowser("google")
                            return
                        }
                        epic.log("sign-in window for " + host + " opened inside the popup")
                        childLoader.active = true
                        request.openIn(childLoader.item)
                    }
                    onRenderProcessTerminated: epic.log("sign-in page's web process ended")
                }
            }

            // A sign-in window (Google's, say) Epic's page opened, shown over
            // the page until it closes itself.
            Loader {
                id: childLoader
                anchors.fill: loginLoader
                active: false
                z: 2
                sourceComponent: WebEngineView {
                    id: childView
                    profile: epic.profile
                    backgroundColor: "white"
                    // The sign-in can end on Epic's redirect page in here too.
                    onLoadingChanged: (info) => epic.takeCode(childView, info)
                    onNavigationRequested: (request) => epic.filterNavigation(request)
                    onNewWindowRequested: (request) => {
                        // One level is all a sign-in uses; anything deeper
                        // replaces this one.
                        request.openIn(childView)
                    }
                    onWindowCloseRequested: {
                        epic.log("sign-in window closed itself")
                        Qt.callLater(function() { childLoader.active = false })
                    }
                    onRenderProcessTerminated: Qt.callLater(function() { childLoader.active = false })
                }
            }

            Text {
                anchors.centerIn: loginLoader
                visible: !!loginLoader.item && loginLoader.item.loading
                         && loginLoader.item.loadProgress < 60
                text: "Loading Epic Games…"
                color: Theme.textMuted
                font.pixelSize: 14
            }

            // Fallback: the sign-in finished in the browser after all, which
            // leaves the code on Epic's page there. Paste it (or the whole
            // page) here.
            Rectangle {
                id: pasteBar
                property bool open: false
                // "google": sent here because Google will not sign in inside
                // the app; "": the player chose the browser themselves.
                property string reason: ""
                anchors { left: parent.left; right: parent.right; bottom: notice.top
                          leftMargin: 10; rightMargin: 10; bottomMargin: 6 }
                height: pasteBar.open ? pasteColumn.implicitHeight + 28 : 26
                color: pasteBar.open ? Theme.bgControl : "transparent"
                radius: 8
                z: 3

                Text {
                    visible: !pasteBar.open
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "Sign in with your browser instead"
                    color: pasteLinkArea.containsMouse ? Theme.linkHover : Theme.link
                    font.pixelSize: 15
                    font.underline: true
                    MouseArea {
                        id: pasteLinkArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: epic.continueInBrowser("chosen by the player")
                    }
                }

                Column {
                    id: pasteColumn
                    visible: pasteBar.open
                    anchors { left: parent.left; right: parent.right; top: parent.top; margins: 14 }
                    spacing: 10

                    Text {
                        width: parent.width
                        wrapMode: Text.WordWrap
                        text: (pasteBar.reason === "google"
                               ? "Google doesn't allow signing in inside apps, so Epic's sign-in "
                                 + "has opened in your browser. "
                               : "Epic's sign-in has opened in your browser. ")
                              + "Sign in there; Epic then shows a page with an "
                              + "\"authorizationCode\". Copy that page (Ctrl+A, Ctrl+C) and "
                              + "Vortex signs in by itself -- or paste it here. The code works "
                              + "once and expires in a few minutes."
                        color: Theme.textBody
                        font.pixelSize: 15
                    }

                    Row {
                        width: parent.width
                        spacing: 8
                        TextField {
                            id: pasteField
                            width: parent.width - pasteButton.width - 8
                            height: 40
                            leftPadding: 14; rightPadding: 14
                            verticalAlignment: TextInput.AlignVCenter
                            color: Theme.textPrimary
                            font.pixelSize: 15
                            placeholderTextColor: Theme.textGhost
                            background: Rectangle {
                                radius: 10
                                color: Theme.bgInput
                                border.width: pasteField.activeFocus ? 2 : 1
                                border.color: pasteField.activeFocus ? Theme.focusRing : Theme.inputBorder
                            }
                            echoMode: TextInput.Password
                            placeholderText: "Paste the code or the whole page"
                            onAccepted: epic.submitPasted(pasteField.text)
                        }
                        PillButton {
                            id: pasteButton
                            size: 40
                            text: "Sign in"
                            kind: "primary"
                            onClicked: epic.submitPasted(pasteField.text)
                        }
                    }

                    Text {
                        text: "Open the browser again"
                        color: reopenArea.containsMouse ? Theme.linkHover : Theme.link
                        font.pixelSize: 15
                        font.underline: true
                        MouseArea {
                            id: reopenArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: Qt.openUrlExternally(epic.loginUrl)
                        }
                    }
                }
            }
        }
    }
}
