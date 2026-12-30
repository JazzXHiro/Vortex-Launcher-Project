pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Vortex

// Shown once, on a fresh install, before the user has entered any credentials.
//
// The guiding constraint: Vortex is fully usable with nothing filled in here.
// The Steam scan, playtime tracking and the local recommender never needed an
// API key. IGDB adds metadata and the Discover catalog; SteamGridDB adds
// artwork. So every pane is skippable, "Skip" is a peer of "Continue" rather
// than fine print, and the welcome pane says plainly what already works.
//
// Everything here is also reachable afterwards from Settings, so skipping is
// recoverable without a reinstall.
Popup {
    id: wizardRoot

    property var api: vortexApi

    // 0 welcome, 1 credentials, 2 catalog
    property int pane: 0
    property string statusMessage: ""
    property bool statusIsError: false
    property bool savedKeys: false
    property bool validating: false

    readonly property string igdbUrl: "https://dev.twitch.tv/console/apps"
    readonly property string sgdbUrl: "https://www.steamgriddb.com/profile/preferences/api"

    modal: true
    focus: true
    closePolicy: Popup.NoAutoClose
    parent: Overlay.overlay
    width: parent ? parent.width : 0
    height: parent ? parent.height : 0
    padding: 0

    background: Rectangle { color: Theme.bgSunken }

    function finish() {
        wizardRoot.close();
    }

    // Continue and Back, for their buttons and for the pad's A and B.
    function next() {
        if (wizardRoot.pane === 0) {
            wizardRoot.statusMessage = "";
            wizardRoot.pane = 1;
        } else if (wizardRoot.pane === 1) {
            wizardRoot.saveAndAdvance();
        } else {
            wizardRoot.finish();
        }
    }
    function back() {
        if (wizardRoot.pane === 0)
            return;
        wizardRoot.statusMessage = "";
        wizardRoot.pane = wizardRoot.pane - 1;
    }

    function saveAndAdvance() {
        // Empty fields are legal: saveCredentials treats "" as "leave alone",
        // so a user who fills in only SteamGridDB is not forced to invent IGDB
        // values to get past this pane.
        const anyEntered = idField.text.trim() !== ""
                        || secretField.text.trim() !== ""
                        || sgdbField.text.trim() !== "";

        if (!anyEntered) {
            wizardRoot.statusMessage = "";
            wizardRoot.pane = 2;
            return;
        }

        const ok = wizardRoot.api.saveCredentials(idField.text, secretField.text,
                                                  sgdbField.text);
        if (!ok) {
            wizardRoot.statusIsError = true;
            wizardRoot.statusMessage = "Could not write analytics/.env. "
                                     + "Check that the install folder is writable.";
            return;
        }

        wizardRoot.savedKeys = true;
        wizardRoot.statusIsError = false;
        wizardRoot.statusMessage = "Saved. Checking the keys...";
        wizardRoot.validating = true;

        // Checked against the real providers, because a wrong key used to be
        // accepted in silence: every lookup failed for the rest of the session
        // and the only evidence was a line in a log file. Saving still went
        // through above -- an offline machine must not stop someone entering a
        // key they know is good.
        wizardRoot.api.validateCredentials(idField.text, secretField.text,
                                           sgdbField.text);
        wizardRoot.pane = 2;
    }

    Connections {
        target: wizardRoot.api

        function onCredentialsValidated(result) {
            wizardRoot.validating = false;

            const igdbOk = result.igdbOk === true;
            const sgdbOk = result.sgdbOk === true;

            if (igdbOk && sgdbOk) {
                wizardRoot.statusIsError = false;
                wizardRoot.statusMessage = "Both keys work.";
                return;
            }

            // Report the specific failure rather than a generic one: "rejected"
            // means re-enter the key, "could not reach" means check the
            // network, and telling someone the wrong one wastes their evening.
            const problems = [];
            if (!igdbOk && result.igdbDetail) problems.push("IGDB: " + result.igdbDetail);
            if (!sgdbOk && result.sgdbDetail) problems.push("SteamGridDB: " + result.sgdbDetail);

            wizardRoot.statusIsError = true;
            wizardRoot.statusMessage = problems.join("  ");
        }

        function onCatalogRefreshFinished(ok, details) {
            wizardRoot.statusIsError = !ok;
            wizardRoot.statusMessage = ok
                ? "Catalog ready. Discover is populated."
                : ("Catalog fetch failed: " + details);
        }
    }

    // ── Reusable labelled input ───────────────────────────────────────────
    component LabelledField: ColumnLayout {
        id: fieldRoot
        property string label: ""
        property string hint: ""
        property alias text: input.text
        property alias echoMode: input.echoMode
        property bool alreadySet: false

        spacing: 6
        Layout.fillWidth: true

        RowLayout {
            spacing: 10
            Text {
                text: fieldRoot.label
                color: Theme.textPrimary
                font.pixelSize: 16; font.weight: Font.Bold
            }
            // A key already in .env is never echoed back into the field --
            // it is a secret and this is a plain text box. Say it is set
            // instead, so an empty field does not read as "not configured".
            Text {
                visible: fieldRoot.alreadySet
                text: "Already set. Leave blank to keep it."
                color: Theme.positiveText
                font.pixelSize: 14
            }
        }

        TextField {
            id: input
            Layout.fillWidth: true
            Layout.preferredHeight: 44
            leftPadding: 14; rightPadding: 14
            verticalAlignment: TextInput.AlignVCenter
            color: Theme.textPrimary
            font.pixelSize: 16
            selectByMouse: true
            placeholderText: fieldRoot.hint
            placeholderTextColor: Theme.textGhost
            Accessible.name: fieldRoot.label
            background: Rectangle {
                radius: 8
                color: Theme.bgInput
                border.width: input.activeFocus ? 2 : 1
                border.color: input.activeFocus ? Theme.focusRing : Theme.inputBorder
            }
        }
    }

    component Title: Text {
        color: Theme.textPrimary
        font.pixelSize: 36; font.weight: Font.Black; font.letterSpacing: -0.6
    }
    component Prose: Text {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: Theme.textBody
        font.pixelSize: 17
        lineHeight: 1.25
    }

    contentItem: Item {
        Flickable {
            anchors.fill: parent
            contentWidth: width
            contentHeight: Math.max(height, step.implicitHeight + 96)
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: VortexScrollBar { }

            ColumnLayout {
                id: step
                width: Math.min(620, parent.width - 64)
                anchors.centerIn: parent
                spacing: 18

                Text {
                    text: "Step " + (wizardRoot.pane + 1) + " of 3"
                    color: Theme.textSecondary
                    font.pixelSize: 16
                    Layout.bottomMargin: -10
                }

                // 0 — Welcome
                ColumnLayout {
                    visible: wizardRoot.pane === 0
                    spacing: 18

                    Title { text: "Welcome to Vortex" }
                    Prose {
                        text: "Your Steam library, playtime tracking and recommendations "
                            + "already work. Nothing below is required, and you can close this "
                            + "and start using Vortex right now."
                    }
                    Prose { text: "Two optional, free accounts add:" }
                    Repeater {
                        model: [
                            { title: "Cover art, hero images and logos",
                              body: "SteamGridDB. Without it, games show a plain title card." },
                            { title: "Discover: games you don't own yet",
                              body: "IGDB. Without it, recommendations cover your own library only." }
                        ]
                        delegate: ColumnLayout {
                            id: benefitRow
                            required property var modelData
                            spacing: 2
                            Layout.fillWidth: true
                            Text {
                                Layout.fillWidth: true
                                text: benefitRow.modelData.title
                                color: Theme.textPrimary
                                font.pixelSize: 17; font.weight: Font.Bold
                                wrapMode: Text.WordWrap
                            }
                            Text {
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                text: benefitRow.modelData.body
                                color: Theme.textSecondary
                                font.pixelSize: 16
                            }
                        }
                    }
                    Prose {
                        text: "You can do this later from Settings at any time."
                        color: Theme.textSecondary
                        font.pixelSize: 16
                    }
                }

                // 1 — Credentials
                ColumnLayout {
                    visible: wizardRoot.pane === 1
                    spacing: 16

                    Title { text: "API keys" }
                    Prose { text: "Both are free. Fill in either, both, or neither." }

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.topMargin: 4
                        Text {
                            Layout.fillWidth: true
                            text: "IGDB, through Twitch"
                            color: Theme.textPrimary
                            font.pixelSize: 19; font.weight: Font.Bold
                        }
                        TextLink {
                            text: "Create an app"
                            onClicked: Qt.openUrlExternally(wizardRoot.igdbUrl)
                        }
                    }
                    Prose {
                        Layout.topMargin: -8
                        text: "Set the OAuth redirect URL to http://localhost. It is not used. "
                            + "The client secret is shown only once, at creation."
                        color: Theme.textSecondary
                        font.pixelSize: 15
                    }
                    LabelledField {
                        id: idField
                        label: "Client ID"
                        hint: "Paste your Twitch application's client ID"
                        alreadySet: wizardRoot.api.credentialStatus().igdb
                    }
                    LabelledField {
                        id: secretField
                        label: "Client secret"
                        hint: "Paste your Twitch application's client secret"
                        echoMode: TextInput.Password
                        alreadySet: wizardRoot.api.credentialStatus().igdb
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.topMargin: 10
                        Text {
                            Layout.fillWidth: true
                            text: "SteamGridDB"
                            color: Theme.textPrimary
                            font.pixelSize: 19; font.weight: Font.Bold
                        }
                        TextLink {
                            text: "Get your key"
                            onClicked: Qt.openUrlExternally(wizardRoot.sgdbUrl)
                        }
                    }
                    LabelledField {
                        id: sgdbField
                        label: "API key"
                        hint: "Paste your SteamGridDB API key"
                        echoMode: TextInput.Password
                        alreadySet: wizardRoot.api.credentialStatus().steamgriddb
                    }
                }

                // 2 — Catalog
                ColumnLayout {
                    visible: wizardRoot.pane === 2
                    spacing: 18

                    Title { text: "Build the Discover catalog" }
                    Prose {
                        text: "Vortex can download around 13,000 games to recommend titles "
                            + "you don't already own: rated games on every platform from IGDB, "
                            + "plus well-reviewed games popular on Steam. This takes about five "
                            + "minutes and only needs doing once."
                    }
                    Prose {
                        visible: !wizardRoot.api.credentialStatus().igdb
                        text: "IGDB credentials are not set, so this step is unavailable. "
                            + "Your own library is still recommended normally."
                        color: Theme.caution
                        font.pixelSize: 16
                    }
                    RowLayout {
                        spacing: 12
                        visible: wizardRoot.api.credentialStatus().igdb
                        PillButton {
                            text: wizardRoot.api.catalogRefreshing ? "Downloading\u2026" : "Download catalog"
                            enabled: !wizardRoot.api.catalogRefreshing
                            onClicked: {
                                wizardRoot.statusIsError = false;
                                wizardRoot.statusMessage =
                                    "Downloading. You can keep using Vortex while "
                                    + "this runs in the background.";
                                wizardRoot.api.refreshCatalog();
                            }
                        }
                        BusyIndicator {
                            running: wizardRoot.api.catalogRefreshing
                            visible: running
                            implicitWidth: 28
                            implicitHeight: 28
                        }
                    }
                    Prose {
                        text: "Skipping is fine. Discover stays sparse until you run this "
                            + "from Settings later."
                        color: Theme.textSecondary
                        font.pixelSize: 16
                    }
                }

                Text {
                    Layout.fillWidth: true
                    visible: wizardRoot.statusMessage !== ""
                    text: wizardRoot.statusMessage
                    wrapMode: Text.WordWrap
                    color: wizardRoot.statusIsError ? Theme.dangerText : Theme.positiveText
                    font.pixelSize: 16
                }

                // Skip is a peer of Continue, not fine print. The whole setup is
                // optional and the UI should not pretend otherwise.
                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 10
                    spacing: 10
                    PillButton {
                        text: wizardRoot.pane === 2 ? "Skip" : "Skip all"
                        onClicked: wizardRoot.finish()
                    }
                    Item { Layout.fillWidth: true }
                    PillButton {
                        visible: wizardRoot.pane > 0
                        text: "Back"
                        onClicked: wizardRoot.back()
                    }
                    PillButton {
                        text: wizardRoot.pane === 2 ? "Finish" : "Continue"
                        kind: "primary"
                        onClicked: wizardRoot.next()
                    }
                }
            }
        }
    }
}
