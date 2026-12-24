// VortexBridge's Epic Games Store half: sign-in, the owned library, and
// installs, updates, imports and uninstalls through Legendary. Installed Epic
// games themselves are listed by the scan in vortex_bridge.cpp
// (collectEpicInstalls()) and launched by launchGameFrom() like any other row.
//
// Everything here logs to vortex.log under an [Epic*] category, and every
// Legendary process under [Legendary] -- see legendary_runner.h. Credentials
// never reach a log: the sign-in code is registered with vlog::add_secret()
// before it goes anywhere, and Legendary's own token never leaves its folder.

#include "vortex_bridge.h"

#include "epic_manager.h"
#include "library_facts.h"
#include "legendary_runner.h"
#include "preference_manager.h"
#include "stats_manager.h"
#include "steamgriddb_manager.h"
#include "vortex_log.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStorageInfo>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QtWebEngineCore/QWebEngineCookieStore>
#include <QtWebEngineQuick/QQuickWebEngineProfile>

#include <algorithm>
#include <cmath>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#endif

// From vortex_bridge.cpp.
QString findImagePath(const fs::path &gameDir, const std::string &type);
QString formatPlaytimeLabel(long long seconds);
std::string makePtKey(const BridgeGame &bg);

namespace {

using legendary::Job;

std::string s(const QString &q) { return q.toStdString(); }

QString gib(double bytes) {
    return QString::number(bytes / (1024.0 * 1024.0 * 1024.0), 'f', 1) + " GiB";
}

// Runs fn on a fresh thread that deletes itself.
template <typename Fn>
void runDetached(QObject *owner, Fn fn) {
    QThread *thread = QThread::create(std::move(fn));
    QObject::connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    (void)owner;
    thread->start();
}

// The first keyImage of the wanted types, in order of preference.
QString keyImage(const QJsonArray &images, std::initializer_list<const char *> types) {
    for (const char *type : types)
        for (const QJsonValue &v : images) {
            const QJsonObject img = v.toObject();
            if (img.value("type").toString() == QLatin1String(type)) {
                const QString url = img.value("url").toString();
                if (!url.isEmpty()) return url;
            }
        }
    return {};
}

// A store page slug, where Epic's catalog entry carries one.
QString storeSlug(const QJsonObject &meta) {
    const QJsonObject attrs = meta.value("customAttributes").toObject();
    QString slug = attrs.value("com.epicgames.app.productSlug").toObject().value("value").toString();
    if (slug.isEmpty()) {
        for (const QJsonValue &v :
             meta.value("catalogNs").toObject().value("mappings").toArray()) {
            const QJsonObject m = v.toObject();
            if (m.value("pageType").toString() == QLatin1String("productHome")) {
                slug = m.value("pageSlug").toString();
                break;
            }
        }
    }
    // "control/home" -> "control"
    if (slug.endsWith("/home")) slug.chop(5);
    return slug;
}

// Legendary's `list` errors that mean the session is gone, not that Epic or
// the network is down.
bool isAuthFailure(const legendary::Result &r) {
    const QString err = QString::fromUtf8(r.err);
    return err.contains("Login failed") || err.contains("No saved credentials") ||
           err.contains("not logged in", Qt::CaseInsensitive) ||
           err.contains("Invalid token") || err.contains("invalid_grant") ||
           err.contains("errors.com.epicgames.account.auth_token");
}

// Why an owned entry is a companion of a game rather than a game: a public
// test build, a beta, a soundtrack, a modding tool. Epic files most of these
// exactly like games ("games" category, no main-game link), so after the
// one tag that does say it (digitalextras) the title is all there is to go
// on. Empty when it is a game.
QString companionReason(const QString &title, const QJsonArray &categories) {
    for (const QJsonValue &c : categories) {
        const QString path = c.toObject().value("path").toString();
        if (path == QLatin1String("digitalextras") || path == QLatin1String("addons"))
            return QStringLiteral("extra content (") + path + ")";
    }
    static const QRegularExpression companionRe(
        "(public test(ing)?|test branch|tech beta|\\bptr$|\\(beta\\)|beta$|soundtrack|"
        "pre-game editor|resource archiver|legacy mode)",
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch m = companionRe.match(title.trimmed());
    if (m.hasMatch())
        return "companion entry (\"" + m.captured(1) + "\" in the title)";
    return {};
}

// epic_clean_title() for a QString.
QString cleanTitle(const QString &title) {
    return QString::fromStdString(epic_clean_title(title.trimmed().toStdString()));
}

// One RFC 4180 CSV line.
QStringList parseCsvLine(const QString &line) {
    QStringList fields;
    QString field;
    bool quoted = false;
    for (int i = 0; i < line.size(); ++i) {
        const QChar c = line[i];
        if (quoted) {
            if (c == '"' && i + 1 < line.size() && line[i + 1] == '"') { field += '"'; ++i; }
            else if (c == '"') quoted = false;
            else field += c;
        } else if (c == '"') {
            quoted = true;
        } else if (c == ',') {
            fields << field;
            field.clear();
        } else {
            field += c;
        }
    }
    fields << field;
    return fields;
}

QStringList subfolders(const QString &path) {
    return QDir(path).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
}

#ifdef _WIN32
bool isFixedDrive(const QString &root) {
    return GetDriveTypeW(reinterpret_cast<const wchar_t *>(root.utf16())) == DRIVE_FIXED;
}
#endif

} // namespace

// ─────────────────────────────────────────────────────────────────────────────
// State
// ─────────────────────────────────────────────────────────────────────────────

bool VortexBridge::legendaryAvailable() const { return legendary::available(); }

QString VortexBridge::epicOwnedStatus() const {
    if (!legendary::available())
        return QStringLiteral("Epic sign-in needs Legendary, which this build doesn't include");
    if (!m_epicSignedIn)
        return m_epicOwnedError.isEmpty()
                   ? QStringLiteral("Sign in to Epic to see the games you own there")
                   : m_epicOwnedError;
    if (m_epicOwnedInFlight && m_ownedEpicAll.isEmpty())
        return QStringLiteral("Loading your Epic library…");
    return m_epicOwnedError;
}

void VortexBridge::logEpic(QString category, QString message) {
    if (!category.startsWith("Epic")) category = "Epic" + category;
    vlog::line(s(category), "(ui) " + s(message));
}

void VortexBridge::initEpic() {
    loadOwnedEpicCache();
    loadEpicPending();

    // Startup state, off the UI thread: hashing the exe reads 17 MB.
    const bool flaggedSignedIn = m_epicSignedIn;
    runDetached(this, [this, flaggedSignedIn]() {
        vlog::line("EpicAuth", std::string("startup: settings say ") +
                               (flaggedSignedIn ? "signed in" : "not signed in"));
        legendary::logStartupState();
        const bool session = legendary::hasStoredSession();
        if (flaggedSignedIn && !session && legendary::available()) {
            // Legendary's folder was cleared, or this is a new build folder
            // whose settings were copied: the popup's cookies may still have a
            // session to sign it back in with.
            vlog::line("EpicAuth", "signed-in flag set but Legendary has no session -- "
                                   "asking the sign-in popup for a fresh code");
            QMetaObject::invokeMethod(this, [this]() {
                m_epicCodeAsked = true;
                emit epicCodeWanted();
            }, Qt::QueuedConnection);
        }
        // The owned list again at once, ahead of the mood picker and the
        // scan: legendary needs no UI. Asked only with a live sign-in.
        QMetaObject::invokeMethod(this, [this]() {
            refreshOwnedStores(QStringLiteral("startup"), false, false, true);
        }, Qt::QueuedConnection);
    });

    // Quitting mid-download pauses it: the job objects die with their Job,
    // and the next start offers Resume from what is saved here.
    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, [this]() {
        bool any = false;
        for (auto it = m_epicJobs.begin(); it != m_epicJobs.end(); ++it) {
            if (!it.value()) continue;
            auto p = m_epicPending.find(it.key());
            if (p == m_epicPending.end()) continue;
            p->paused = true;
            any = true;
            vlog::line("EpicInstall", s(p->title) + ": Vortex is quitting at " +
                                      QString::number(p->percent, 'f', 1).toStdString() +
                                      "% -- paused; Resume is offered on the next start");
        }
        if (any) saveEpicPending();
    });
}

// ─────────────────────────────────────────────────────────────────────────────
// Installed games: what the scan lists
// ─────────────────────────────────────────────────────────────────────────────

std::vector<EpicGame> VortexBridge::collectEpicInstalls() const {
    std::vector<EpicGame> games = legendary::installedGames();
    const size_t fromLegendary = games.size();
    int adopted = 0;
    for (EpicGame &egl : read_installed_epic_games(true)) {
        bool listed = false;
        for (EpicGame &g : games) {
            if (g.appName == egl.appName || epic_install_matches(g, egl.installDir)) {
                // Imported into Legendary: Legendary's row, the launcher's ids
                // where Legendary's metadata had none.
                if (g.catalogNamespace.empty()) g.catalogNamespace = egl.catalogNamespace;
                if (g.catalogItemId.empty())    g.catalogItemId    = egl.catalogItemId;
                listed = true;
                ++adopted;
                break;
            }
        }
        if (!listed) games.push_back(std::move(egl));
    }
    vlog::line("EpicScan", std::to_string(fromLegendary) + " managed by Legendary, " +
                           std::to_string(games.size() - fromLegendary) +
                           " by the Epic Games Launcher" +
                           (adopted ? " (" + std::to_string(adopted) +
                                          " in both, listed as Legendary's)"
                                    : std::string()));
    return games;
}

EpicGame VortexBridge::epicGameOf(const BridgeGame &bg) {
    EpicGame g;
    g.appName          = bg.epicAppName;
    g.catalogNamespace = bg.epicNamespace;
    g.catalogItemId    = bg.epicItemId;
    g.displayName      = bg.name;
    g.installDir       = bg.installDir;
    g.viaLegendary     = bg.epicViaLegendary;
    return g;
}

bool VortexBridge::legendaryLaunch(const EpicGame &game) {
    QStringList args{ "launch", QString::fromStdString(game.appName) };
    // Signed out, Legendary cannot fetch the exchange code a game signs in
    // with; offline mode starts the games that allow it.
    if (!legendary::hasStoredSession()) {
        args << "--offline";
        vlog::line("EpicLaunch", game.displayName + ": no Epic session stored -- launching "
                                 "offline; games that need Epic online will refuse");
    }
    const legendary::Result r = legendary::run(args, 90000, "launch " +
                                               QString::fromStdString(game.displayName));
    if (!r.ok)
        vlog::item("EpicLaunch", game.displayName, vlog::Status::Fail,
                   "Legendary would not launch it: " + s(r.errorLine()));
    return r.ok;
}

void VortexBridge::uninstallEpicGame(const BridgeGame &bg) {
    const QString app = QString::fromStdString(bg.epicAppName);
    if (!bg.epicViaLegendary) {
        // The Epic Games Launcher's install: it removes it, after its own
        // prompt. Deleting the folder under it would leave the launcher (and
        // so this scan) still listing the game.
        vlog::line("EpicUninstall", bg.name + ": installed by the Epic Games Launcher -- "
                                    "opening its library to remove it there; Vortex rescans "
                                    "once " + bg.installDir.u8string() + " is gone");
        if (open_epic_library())
            watchRiotUninstall(bg.installDir, "Epic Games Launcher");
        return;
    }
    // Vortex's own install: the details page has already confirmed.
    vlog::line("EpicUninstall", bg.name + " (" + bg.epicAppName + "): uninstalling through "
                                "Legendary from " + bg.installDir.u8string());
    auto mutex = m_legendaryMutex;
    const std::string name = bg.name;
    runDetached(this, [this, app, name, mutex]() {
        legendary::Result r;
        {
            std::lock_guard<std::mutex> lock(*mutex);
            r = legendary::run({ "-y", "uninstall", app }, 30 * 60 * 1000,
                               "uninstall " + QString::fromStdString(name));
        }
        vlog::item("EpicUninstall", name, r.ok ? vlog::Status::Ok : vlog::Status::Fail,
                   r.ok ? "removed -- rescanning" : "Legendary failed: " + s(r.errorLine()));
        QMetaObject::invokeMethod(this, [this, app]() {
            m_epicUpdates.remove(app);
            emit epicUpdatesChanged();
            loadGames();
        }, Qt::QueuedConnection);
    });
}

// ─────────────────────────────────────────────────────────────────────────────
// Sign-in
// ─────────────────────────────────────────────────────────────────────────────

void VortexBridge::setEpicAuthCode(QString code) {
    code = code.trimmed();
    if (code.isEmpty()) {
        vlog::line("EpicAuth", "no authorization code: the sign-in popup's Epic session is "
                               "gone (signed out on the web, or expired)");
        if (m_epicSignedIn) {
            m_epicSignedIn = false;
            m_epicOwnedError = QStringLiteral("Your Epic sign-in expired. Sign in again.");
            saveSettings();
            rebuildOwnedEpicGames();
        }
        m_epicCodeAsked = false;
        emit epicAccountChanged();
        return;
    }
    if (!legendary::available()) {
        vlog::line("EpicAuth", "got a code but legendary.exe is missing -- cannot sign in");
        m_epicOwnedError = QStringLiteral("Epic sign-in needs Legendary, which this build doesn't include");
        emit epicAccountChanged();
        return;
    }
    vlog::add_secret(s(code));
    vlog::line("EpicAuth", "got an authorization code from the popup (" +
                           std::to_string(code.size()) + " chars, redacted) -- handing it "
                           "to Legendary");
    m_epicOwnedInFlight = true;
    noteOwnedRefreshing();
    emit epicAccountChanged();

    auto mutex = m_legendaryMutex;
    runDetached(this, [this, code, mutex]() {
        legendary::Result auth, status;
        {
            std::lock_guard<std::mutex> lock(*mutex);
            auth = legendary::run({ "auth", "--code", code }, 90000, "sign-in", { code });
            if (auth.ok)
                status = legendary::run({ "status", "--json", "--offline" }, 30000,
                                        "account status");
        }
        QString account;
        if (status.ok)
            account = QJsonDocument::fromJson(status.out).object().value("account").toString();
        if (account == QLatin1String("<not logged in>")) account.clear();
        const bool ok = legendary::signInSucceeded(auth);
        const QString error = auth.errorLine();
        vlog::item("EpicAuth", "sign-in", ok ? vlog::Status::Ok : vlog::Status::Fail,
                   ok ? "signed in as " + (account.isEmpty() ? std::string("(name unknown)")
                                                             : s(account))
                      : "Legendary refused the code: " + s(error));

        QMetaObject::invokeMethod(this, [this, ok, account, error]() {
            finishEpicSignIn(ok, account, ok ? QString() : "Epic didn't accept the sign-in: " + error);
        }, Qt::QueuedConnection);
    });
}

void VortexBridge::finishEpicSignIn(bool ok, const QString &account, const QString &error) {
    m_epicOwnedInFlight = false;
    noteOwnedRefreshing();
    m_epicCodeAsked = false;
    if (ok) {
        m_epicSignedIn = true;
        if (!account.isEmpty()) m_epicAccount = account;
        m_epicOwnedError.clear();
        saveSettings();
        emit epicAccountChanged();
        rebuildOwnedEpicGames();   // the cached list, until the fresh one lands
        m_epicOwnedClock.invalidate();
        m_epicOwnedTrigger = QStringLiteral("signed in");
        fetchOwnedEpicGames();
        refreshEpicImportable();
        m_epicUpdateClock.invalidate();
        checkEpicUpdates();
    } else {
        m_epicSignedIn = false;
        m_epicOwnedError = error;
        saveSettings();
        emit epicAccountChanged();
        rebuildOwnedEpicGames();
    }
}

// ─────────────────────────────────────────────────────────────────────────────
// Clipboard watch for the browser sign-in
// ─────────────────────────────────────────────────────────────────────────────

void VortexBridge::watchClipboardForEpicCode(bool on) {
    if (!m_epicClipboard) {
        if (!on) return;
        m_epicClipboard = new legendary::ClipboardCodeWatcher(this);
        connect(m_epicClipboard, &legendary::ClipboardCodeWatcher::codeFound, this,
                [this](const QString &code) {
                    emit epicClipboardCodeTaken();
                    setEpicAuthCode(code);
                });
    }
    m_epicClipboard->setActive(on);
}

void VortexBridge::signOutEpic(QObject *profile) {
    vlog::line("EpicAuth", "signing out: clearing the popup's cookies and Legendary's session");
    if (auto *webProfile = qobject_cast<QQuickWebEngineProfile *>(profile))
        webProfile->cookieStore()->deleteAllCookies();

    m_epicSignedIn = false;
    m_epicAccount.clear();
    m_epicOwnedError.clear();
    m_epicOwnedClock.invalidate();
    m_ownedEpicAll.clear();
    m_epicImportable.clear();
    m_epicUpdates.clear();
    saveOwnedEpicCache();
    saveSettings();
    rebuildOwnedEpicGames();
    emit epicAccountChanged();
    emit epicImportableChanged();
    emit epicUpdatesChanged();

    if (!legendary::available()) return;
    auto mutex = m_legendaryMutex;
    runDetached(this, [mutex]() {
        std::lock_guard<std::mutex> lock(*mutex);
        const legendary::Result r = legendary::run({ "auth", "--delete" }, 30000, "sign-out");
        vlog::item("EpicAuth", "sign-out", r.ok ? vlog::Status::Ok : vlog::Status::Fail,
                   r.ok ? "Legendary's session deleted; installed games stay installed"
                        : s(r.errorLine()));
    });
}

// ─────────────────────────────────────────────────────────────────────────────
// Owned library
// ─────────────────────────────────────────────────────────────────────────────

void VortexBridge::requestOwnedEpicRefresh(bool force, const QString &trigger) {
    const std::string why = "[" + s(trigger) + "] ";
    if (!legendary::available()) {
        vlog::line("EpicOwned", why + "skipped: this build has no Legendary");
        return;
    }
    if (!m_epicSignedIn) {
        vlog::line("EpicOwned", why + "skipped: not signed in to Epic");
        return;
    }
    if (m_epicOwnedInFlight) {
        vlog::line("EpicOwned", why + "skipped: a fetch is already running (" +
                                std::to_string(m_epicOwnedClock.elapsed() / 1000) + " s, started by " +
                                s(m_epicOwnedTrigger) + ")");
        return;
    }
    if (!force && !m_showUninstalled) {
        vlog::line("EpicOwned", why + "skipped: NOT INSTALLED is off");
        return;
    }
    constexpr qint64 kMinIntervalMs = 10 * 60 * 1000;
    if (!force && m_epicOwnedClock.isValid() && m_epicOwnedClock.elapsed() < kMinIntervalMs) {
        vlog::line("EpicOwned", why + "skipped: last fetch was " +
                                std::to_string(m_epicOwnedClock.elapsed() / 60000) +
                                " min ago (every 10 min at most)");
        return;
    }
    if (!legendary::hasStoredSession()) {
        if (m_epicCodeAsked) {
            vlog::line("EpicOwned", why + "skipped: no Legendary session, sign-in already asked for");
            return;
        }
        vlog::line("EpicOwned", why + "no Legendary session -- asking the sign-in popup for a code");
        m_epicCodeAsked = true;
        emit epicCodeWanted();
        return;
    }
    m_epicOwnedTrigger = trigger;
    vlog::line("EpicOwned", why + "running `legendary list --json`" + (force ? " (forced)" : ""));
    fetchOwnedEpicGames();
}

bool VortexBridge::epicOwnedSignedIn(QString *why) const {
    if (!legendary::available()) {
        *why = QStringLiteral("this build has no Legendary");
        return false;
    }
    if (!m_epicSignedIn) {
        *why = QStringLiteral("not signed in to Epic");
        return false;
    }
    // Without a stored session the fetch would open the sign-in popup; these
    // refreshes never do that.
    if (!legendary::hasStoredSession()) {
        *why = QStringLiteral("Legendary holds no Epic session");
        return false;
    }
    return true;
}

void VortexBridge::fetchOwnedEpicGames() {
    if (m_epicOwnedInFlight) return;
    m_epicOwnedInFlight = true;
    m_epicOwnedClock.start();
    if (m_epicOwnedTrigger.isEmpty()) m_epicOwnedTrigger = QStringLiteral("scan finished");
    noteOwnedRefreshing();
    emit epicAccountChanged();
    vlog::phase("Epic owned games");

    auto mutex = m_legendaryMutex;
    runDetached(this, [this, mutex]() {
        legendary::Result r;
        {
            std::lock_guard<std::mutex> lock(*mutex);
            r = legendary::run({ "list", "--json" }, 3 * 60 * 1000, "owned list");
        }
        QVariantList list;
        int dropped = 0, companions = 0;
        // Fab and Unreal marketplace items come once per engine version; the
        // reason is logged once per title, with how many there were.
        QHash<QString, int> notGames;
        QStringList notGameOrder;
        if (r.ok) {
            const QJsonArray games = QJsonDocument::fromJson(r.out).array();
            for (const QJsonValue &v : games) {
                const QJsonObject game = v.toObject();
                const QJsonObject meta = game.value("metadata").toObject();
                const QString app   = game.value("app_name").toString();
                const QString title = cleanTitle(game.value("app_title").toString());
                if (app.isEmpty()) continue;

                if (meta.contains("mainGameItem")) {
                    ++dropped;
                    vlog::item("EpicOwned", s(title), vlog::Status::Skipped, "DLC");
                    continue;
                }
                bool isGame = false;
                const QJsonArray categories = meta.value("categories").toArray();
                for (const QJsonValue &c : categories)
                    if (c.toObject().value("path").toString() == QLatin1String("games"))
                        isGame = true;
                if (!categories.isEmpty() && !isGame) {
                    ++dropped;
                    if (!notGames.contains(title)) notGameOrder << title;
                    ++notGames[title];
                    continue;
                }
                const QString companion = companionReason(title, categories);
                if (!companion.isEmpty()) {
                    ++companions;
                    vlog::item("EpicOwned", s(title), vlog::Status::Skipped, s(companion));
                    continue;
                }
                const QJsonArray images = meta.value("keyImages").toArray();
                const QJsonObject attrs = meta.value("customAttributes").toObject();
                QString thirdParty =
                    attrs.value("ThirdPartyManagedApp").toObject().value("value").toString();
                if (thirdParty.isEmpty())
                    thirdParty = attrs.value("ThirdPartyManagedProvider").toObject()
                                     .value("value").toString();

                QVariantMap entry;
                entry["appName"]   = app;
                entry["name"]      = title.isEmpty() ? app : title;
                entry["namespace"] = meta.value("namespace").toString();
                entry["itemId"]    = meta.value("id").toString();
                entry["cover"]     = keyImage(images, { "DieselGameBoxTall", "OfferImageTall",
                                                        "Thumbnail", "DieselStoreFrontTall" });
                entry["hero"]      = keyImage(images, { "DieselGameBox", "OfferImageWide",
                                                        "DieselStoreFrontWide" });
                entry["logo"]      = keyImage(images, { "DieselGameBoxLogo" });
                entry["slug"]      = storeSlug(meta);
                entry["thirdParty"] = thirdParty;
                entry["dlcCount"]  = game.value("dlcs").toArray().size();
                vlog::item("EpicOwned", s(entry["name"].toString()), vlog::Status::Ok,
                           s(app) + (entry["cover"].toString().isEmpty() ? ", no cover in Epic's catalog"
                                                                        : ", cover found") +
                               (thirdParty.isEmpty() ? std::string()
                                                     : ", installs through " + s(thirdParty)));
                list << entry;
            }
        }
        for (const QString &title : notGameOrder) {
            const int n = notGames.value(title);
            vlog::item("EpicOwned", s(title), vlog::Status::Skipped,
                       "not a game in Epic's catalog" +
                           (n > 1 ? " (" + std::to_string(n) + " entries)" : std::string()));
        }
        const bool authFailed = !r.ok && isAuthFailure(r);
        const QString error = r.ok ? QString() : r.errorLine();
        vlog::line("EpicOwned", r.ok ? std::to_string(list.size()) + " owned games, " +
                                           std::to_string(dropped) + " DLC/non-games and " +
                                           std::to_string(companions) +
                                           " companion entries (betas, test builds, "
                                           "soundtracks, tools) left out"
                                     : authFailed ? "session rejected by Epic -- re-auth needed"
                                                  : "could not fetch: " + s(error));

        QMetaObject::invokeMethod(this, [this, list, ok = r.ok, authFailed, error]() {
            m_epicOwnedInFlight = false;
            const std::string tag = "[" + s(m_epicOwnedTrigger) + "] ";
            vlog::line("EpicOwned", tag + "`legendary list` took " +
                                    std::to_string(m_epicOwnedClock.elapsed()) + " ms");
            if (ok) {
                // What changed since the last list, by app name.
                QHash<QString, QString> before, after;
                for (const QVariant &v : m_ownedEpicAll)
                    before.insert(v.toMap().value("appName").toString(), v.toMap().value("name").toString());
                for (const QVariant &v : list)
                    after.insert(v.toMap().value("appName").toString(), v.toMap().value("name").toString());
                int added = 0, removed = 0;
                for (auto it = after.constBegin(); it != after.constEnd(); ++it)
                    if (!before.contains(it.key())) {
                        ++added;
                        vlog::item("EpicOwned", s(it.value()), vlog::Status::Ok,
                                   "new in the owned list (" + s(it.key()) + ")");
                    }
                for (auto it = before.constBegin(); it != before.constEnd(); ++it)
                    if (!after.contains(it.key())) {
                        ++removed;
                        vlog::item("EpicOwned", s(it.value()), vlog::Status::Skipped,
                                   "no longer in the owned list (" + s(it.key()) + ")");
                    }
                vlog::line("EpicOwned", tag + std::to_string(list.size()) + " owned games (" +
                                        std::to_string(added) + " new, " + std::to_string(removed) +
                                        " gone since the last list)");
                m_ownedEpicAll = list;
                m_epicOwnedError.clear();
                m_epicCodeAsked = false;
                saveOwnedEpicCache();
                rebuildOwnedEpicGames();
            } else if (authFailed && !m_epicCodeAsked) {
                // One silent try with the popup's cookies before giving up.
                m_epicCodeAsked = true;
                emit epicCodeWanted();
            } else if (authFailed) {
                m_epicSignedIn = false;
                m_epicOwnedError = QStringLiteral("Your Epic sign-in expired. Sign in again.");
                saveSettings();
                rebuildOwnedEpicGames();
            } else {
                m_epicOwnedError = "Couldn't refresh your Epic library (" + error +
                                   ") -- showing the last list";
            }
            if (!ok)
                vlog::line("EpicOwned", tag + "fetch failed" +
                                        (authFailed ? std::string(" (session rejected)") : std::string()) +
                                        " -- keeping the cached list of " +
                                        std::to_string(m_ownedEpicAll.size()));
            m_epicOwnedTrigger.clear();
            noteOwnedRefreshing();
            emit epicAccountChanged();
        }, Qt::QueuedConnection);
    });
}

void VortexBridge::rebuildOwnedEpicGames() {
    // Signed out -- by the player, or because Epic ended the session -- the
    // Library shows no Epic NOT INSTALLED games at all, only the sign-in
    // note. The cache file stays (sign-out proper deletes it), so signing
    // back in shows the list again at once.
    if (!m_epicSignedIn) {
        if (!m_ownedEpicGames.isEmpty())
            vlog::line("EpicOwned", "signed out -- Epic's NOT INSTALLED games hidden");
        m_ownedEpicGames.clear();
        emit ownedEpicGamesChanged();
        return;
    }
    QSet<QString> installed;
    for (const BridgeGame &bg : m_internalGames)
        if (bg.source == "Epic" && !bg.epicAppName.empty())
            installed.insert(QString::fromStdString(bg.epicAppName));

    QStringList keys;
    for (const QVariant &v : m_ownedEpicAll) {
        const QString app = v.toMap().value("appName").toString();
        if (!app.isEmpty())
            keys << LibraryFacts::epicKey(app);
    }
    m_facts->recordOwned("epic:" + m_epicAccount, keys);

    const fs::path imageRoot = m_baseDir / "Images";
    QVariantList rows;
    for (const QVariant &v : m_ownedEpicAll) {
        const QVariantMap owned = v.toMap();
        const QString app  = owned.value("appName").toString();
        const QString name = owned.value("name").toString();
        if (app.isEmpty() || name.isEmpty() || installed.contains(app) || isRemovedName(name))
            continue;

        // Art left behind by an earlier install first, Epic's key art otherwise.
        const fs::path gameDir = imageRoot / steamgriddb_image_folder_name(name.toStdString());
        std::error_code ec;
        const bool hasLocalArt = fs::exists(gameDir, ec);
        const auto art = [&](const char *type, const char *key) {
            const QString local = hasLocalArt ? findImagePath(gameDir, type) : QString();
            return local.isEmpty() ? owned.value(key).toString() : local;
        };

        QVariantMap row;
        row["name"]          = name;
        row["source"]        = QStringLiteral("Epic");
        row["isEpic"]        = true;
        row["epicAppName"]   = app;
        row["epicNamespace"] = owned.value("namespace");
        row["epicItemId"]    = owned.value("itemId");
        row["epicThirdParty"] = owned.value("thirdParty");
        row["appid"]         = 0;
        row["steamAppId"]    = 0;
        row["installDir"]    = QString();
        row["gamePath"]      = QString();
        row["installed"]     = false;
        row["matched"]       = false;
        row["notInstalled"]  = true;
        row["coverPath"]     = art("grid", "cover");
        row["heroPath"]      = art("hero", "hero");
        row["logoPath"]      = art("logo", "logo");
        if (row["heroPath"].toString().isEmpty()) row["heroPath"] = row["coverPath"];
        // Epic's own figure: play on this account anywhere, before Vortex.
        const qint64 epicSeconds = m_epicPlaytime.value(app, 0);
        row["playtime"]        = formatPlaytimeLabel(epicSeconds);
        row["playtimeSeconds"] = epicSeconds;
        row["lastPlayedAt"]    = 0;
        row["status"]        = get_game_preference(name.toStdString());
        describeOwnedRow(row);
        rows << row;
    }
    m_ownedEpicGames = rows;
    emit ownedEpicGamesChanged();
    queueMetadataFill();
}

void VortexBridge::loadOwnedEpicCache() {
    QFile file(QString::fromStdString((m_baseDir / "epic_owned_cache.json").string()));
    if (!file.open(QIODevice::ReadOnly)) return;
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    m_epicAccount = root.value("account").toString();
    int companions = 0;
    for (const QVariant &v : root.value("games").toArray().toVariantList()) {
        QVariantMap entry = v.toMap();
        const QString name = cleanTitle(entry.value("name").toString());
        if (!companionReason(name, {}).isEmpty()) {
            ++companions;
            continue;
        }
        entry["name"] = name;
        m_ownedEpicAll << entry;
    }
    vlog::line("EpicOwned", "cache: " + std::to_string(m_ownedEpicAll.size()) +
                            " owned games from epic_owned_cache.json" +
                            (companions ? " (" + std::to_string(companions) +
                                              " companion entries left out)"
                                        : std::string()));
}

void VortexBridge::saveOwnedEpicCache() const {
    QSaveFile file(QString::fromStdString((m_baseDir / "epic_owned_cache.json").string()));
    if (!file.open(QIODevice::WriteOnly)) return;
    QJsonObject root;
    root["account"] = m_epicAccount;
    root["games"]   = QJsonArray::fromVariantList(m_ownedEpicAll);
    file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    if (file.commit())
        vlog::line("EpicOwned", "cache written: " + std::to_string(m_ownedEpicAll.size()) +
                                " games");
}

QVariantMap VortexBridge::ownedEpicEntry(const QString &appName) const {
    for (const QVariant &v : m_ownedEpicAll) {
        const QVariantMap m = v.toMap();
        if (m.value("appName").toString() == appName) return m;
    }
    return {};
}

QString VortexBridge::epicTitleFor(const QString &appName) const {
    const QString owned = ownedEpicEntry(appName).value("name").toString();
    if (!owned.isEmpty()) return owned;
    for (const BridgeGame &bg : m_internalGames)
        if (QString::fromStdString(bg.epicAppName) == appName)
            return QString::fromStdString(bg.name);
    return appName;
}

void VortexBridge::openEpicStorePage(QString appName) {
    const QVariantMap owned = ownedEpicEntry(appName);
    const QString slug = owned.value("slug").toString();
    vlog::line("EpicLaunch", "store page for " + s(epicTitleFor(appName)) +
                             (slug.isEmpty() ? " (no slug -- searching the web store)"
                                             : " (" + s(slug) + ")"));
    if (!slug.isEmpty()) {
        open_epic_store_page(s(slug));
        return;
    }
    QDesktopServices::openUrl(QUrl("https://store.epicgames.com/browse?q=" +
                                   QUrl::toPercentEncoding(epicTitleFor(appName))));
}

// ─────────────────────────────────────────────────────────────────────────────
// Install, pause, resume, cancel, update
// ─────────────────────────────────────────────────────────────────────────────

void VortexBridge::requestEpicDrives() {
    runDetached(this, [this]() {
        QVariantList rows;
        qint64 bestFree = -1;
        int best = -1;
        // Where Vortex last installed to wins the star; else the roomiest.
        QString lastBase;
        for (const legendary::Installed &g : legendary::readInstalled())
            lastBase = QFileInfo(g.installPath).absolutePath();
        for (const QStorageInfo &vol : QStorageInfo::mountedVolumes()) {
            if (!vol.isValid() || !vol.isReady() || vol.isReadOnly()) continue;
            const QString root = QDir::toNativeSeparators(vol.rootPath());
#ifdef _WIN32
            if (!isFixedDrive(root)) continue;
#endif
            QVariantMap row;
            row["drive"]     = root.left(2);
            row["label"]     = vol.name();
            row["path"]      = QDir::toNativeSeparators(root + "Epic Games");
            row["freeBytes"] = static_cast<qlonglong>(vol.bytesAvailable());
            row["isDefault"] = false;
            if (!lastBase.isEmpty() && lastBase.startsWith(root.left(2), Qt::CaseInsensitive))
                best = rows.size(), bestFree = LLONG_MAX;
            else if (bestFree != LLONG_MAX && vol.bytesAvailable() > bestFree)
                best = rows.size(), bestFree = vol.bytesAvailable();
            rows << row;
        }
        if (best >= 0) {
            QVariantMap row = rows[best].toMap();
            row["isDefault"] = true;
            rows[best] = row;
        }
        std::string list;
        for (const QVariant &r : rows)
            list += (list.empty() ? "" : ", ") + s(r.toMap().value("drive").toString()) + " " +
                    s(gib(r.toMap().value("freeBytes").toDouble())) + " free";
        vlog::line("EpicInstall", "drives offered: " + (list.empty() ? std::string("none") : list));
        QMetaObject::invokeMethod(this, [this, rows]() { emit epicDrivesReady(rows); },
                                  Qt::QueuedConnection);
    });
}

void VortexBridge::installEpicGameTo(QString appName, QString basePath) {
    const QString title = epicTitleFor(appName);
    const std::string tag = s(title) + " (" + s(appName) + ")";
    if (m_epicJobs.value(appName)) {
        vlog::line("EpicInstall", tag + ": already running -- ignored");
        return;
    }
    const QVariantMap owned = ownedEpicEntry(appName);
    const QString thirdParty = owned.value("thirdParty").toString();
    if (!legendary::available() || !thirdParty.isEmpty()) {
        vlog::line("EpicInstall", tag + ": " +
                                  (thirdParty.isEmpty() ? std::string("Legendary is not bundled")
                                                        : "installs through " + s(thirdParty) +
                                                              ", which Legendary cannot do") +
                                  " -- handing it to the Epic Games Launcher");
        installEpicGameViaLauncher(appName);
        return;
    }
    basePath = QDir::toNativeSeparators(basePath);
    QDir().mkpath(basePath);
    const QStorageInfo vol(basePath);
    vlog::line("EpicInstall", tag + ": requested into " + s(basePath) + " (" +
                              s(gib(vol.bytesAvailable())) + " free on " +
                              s(QDir::toNativeSeparators(vol.rootPath())) + ")");

    EpicPending pending;
    pending.kind = static_cast<int>(Job::Kind::Install);
    pending.title = title;
    pending.basePath = basePath;
    pending.foldersBefore = subfolders(basePath);
    m_epicPending[appName] = pending;
    startEpicJob(pending.kind, appName, title, basePath, 0);
}

void VortexBridge::installEpicGameViaLauncher(QString appName) {
    const QVariantMap owned = ownedEpicEntry(appName);
    EpicGame g;
    g.appName = s(appName);
    g.catalogNamespace = s(owned.value("namespace").toString());
    g.catalogItemId = s(owned.value("itemId").toString());
    g.displayName = s(epicTitleFor(appName));
    if (!epic_launcher_available() || g.catalogNamespace.empty()) {
        vlog::item("EpicInstall", g.displayName, vlog::Status::Fail,
                   !epic_launcher_available() ? "the Epic Games Launcher is not installed either"
                                              : "no catalog ids for it -- sign in again");
        openEpicStorePage(appName);
        return;
    }
    const std::string uri = epic_launcher_uri(g, "install");
    vlog::line("EpicInstall", g.displayName + ": opening the Epic Games Launcher's install "
                              "dialog -- " + uri + "; Vortex rescans when its manifest appears");
    QDesktopServices::openUrl(QUrl(QString::fromStdString(uri)));

    // Watch for the launcher's finished manifest, for up to six hours.
    auto *timer = new QTimer(this);
    auto clock = std::make_shared<QElapsedTimer>();
    clock->start();
    timer->setInterval(10000);
    connect(timer, &QTimer::timeout, this, [this, timer, clock, app = g.appName,
                                            name = g.displayName]() {
        bool done = false;
        for (const EpicGame &e : read_installed_epic_games())
            if (e.appName == app) done = true;
        if (!done && clock->elapsed() < 6LL * 3600 * 1000) return;
        timer->stop();
        timer->deleteLater();
        vlog::line("EpicInstall", name + (done ? ": the Epic Games Launcher finished -- rescanning"
                                               : ": stopped watching the Epic launcher install "
                                                 "after 6 h"));
        if (done) loadGames();
    });
    timer->start();
}

void VortexBridge::startEpicJob(int kind, const QString &appName, const QString &title,
                                const QString &basePath, double percentBase) {
    const auto k = static_cast<Job::Kind>(kind);
    QStringList args{ "-y", "-v" };
    switch (k) {
        case Job::Kind::Install:
            args << "install" << appName << "--base-path" << basePath << "--skip-sdl";
            break;
        case Job::Kind::Update:
            args << "install" << appName << "--update-only" << "--skip-sdl";
            break;
        case Job::Kind::Repair:
            args << "repair" << appName;
            break;
        case Job::Kind::Import:
            args << "import" << appName << basePath;
            break;
    }
    if (auto p = m_epicPending.constFind(appName); p != m_epicPending.constEnd())
        args << p->extraArgs;
    auto *job = new Job(k, appName, title, args, this);
    connect(job, &Job::progressed, this, &VortexBridge::onEpicJobProgress);
    connect(job, &Job::finished, this, &VortexBridge::onEpicJobFinished);
    if (!job->start()) {
        delete job;
        auto p = m_epicPending.find(appName);
        if (p != m_epicPending.end()) p->paused = true;
        QVariantMap row = m_epicInstalls.value(appName).toMap();
        row["state"] = QStringLiteral("paused");
        row["error"] = QStringLiteral("Legendary could not be started");
        setEpicInstallRow(appName, row);
        saveEpicPending();
        return;
    }
    m_epicJobs[appName] = job;
    auto p = m_epicPending.find(appName);
    if (p != m_epicPending.end()) {
        p->paused = false;
        p->percentBase = percentBase;
        p->rateSamples.clear();
    }
    QVariantMap row;
    row["state"]   = QStringLiteral("starting");
    row["percent"] = static_cast<int>(percentBase);
    row["kind"]    = Job::kindName(k);
    row["done"] = row["total"] = 0;
    row["bytesPerSecond"] = 0;
    row["secondsLeft"] = 0;
    setEpicInstallRow(appName, row);
    saveEpicPending();
}

void VortexBridge::onEpicJobProgress(const QString &appName) {
    Job *job = m_epicJobs.value(appName);
    auto p = m_epicPending.find(appName);
    if (!job || p == m_epicPending.end()) return;
    const legendary::Progress &pr = job->progress();
    if (pr.percent < 0) return;

    // Legendary's figure is of this run; after a resume the run starts again
    // from 0% over what is left, so it is mapped onto what was already done.
    const double overall =
        std::clamp(p->percentBase + (100.0 - p->percentBase) * pr.percent / 100.0, 0.0, 99.0);
    p->percent = std::max(p->percent, overall);

    const double total = pr.installSizeMiB * 1024.0 * 1024.0;
    QVariantMap row = m_epicInstalls.value(appName).toMap();
    row["state"]          = QStringLiteral("downloading");
    row["percent"]        = static_cast<int>(p->percent);
    row["total"]          = static_cast<qulonglong>(total);
    row["done"]           = static_cast<qulonglong>(total * p->percent / 100.0);
    row["bytesPerSecond"] = static_cast<qulonglong>(pr.rawMiBps * 1024.0 * 1024.0);
    row["secondsLeft"]    = static_cast<qlonglong>(std::max<qint64>(0, pr.etaSeconds));
    row.remove("error");
    setEpicInstallRow(appName, row);

    const int decile = static_cast<int>(p->percent / 10.0);
    if (decile != p->lastLoggedDecile) {
        p->lastLoggedDecile = decile;
        vlog::line("EpicInstall", s(p->title) + ": " +
                                  QString::number(p->percent, 'f', 1).toStdString() + "% (" +
                                  s(gib(total * p->percent / 100.0)) + " of " + s(gib(total)) +
                                  "), " + QString::number(pr.rawMiBps, 'f', 1).toStdString() +
                                  " MiB/s, ETA " + vlog::duration(pr.etaSeconds));
        saveEpicPending();
    }
}

void VortexBridge::onEpicJobFinished(const QString &appName, bool ok, bool stopped,
                                     const QString &message) {
    if (Job *job = m_epicJobs.take(appName)) job->deleteLater();
    auto p = m_epicPending.find(appName);
    if (p == m_epicPending.end()) {
        // Cancelled: cancelEpicInstall() took the entry and cleans up.
        m_epicInstalls.remove(appName);
        emit epicInstallsChanged();
        return;
    }
    const auto kind = static_cast<Job::Kind>(p->kind);
    const QString title = p->title;

    if (stopped) {
        QVariantMap row = m_epicInstalls.value(appName).toMap();
        row["state"] = QStringLiteral("paused");
        row["percent"] = static_cast<int>(p->percent);
        row["bytesPerSecond"] = 0;
        setEpicInstallRow(appName, row);
        saveEpicPending();
        return;
    }

    if (!ok && p->extraArgs.isEmpty() &&
        message.contains("shared memory cache is smaller than required")) {
        // Some games need more than Legendary's default 2 GiB download cache
        // (BioShock Infinite: 3.1 GiB), and it stops before downloading a
        // byte, naming the size it needs. The bigger cache when the RAM is
        // there to hold it with a gigabyte to spare; else Legendary's
        // reordering, which needs less memory at some cost in speed.
        static const QRegularExpression needRe("--max-shared-memory (\\d+)");
        const QRegularExpressionMatch m = needRe.match(message);
        const qint64 needMiB = m.hasMatch() ? m.captured(1).toLongLong() : 0;
        qint64 freeMiB = 0;
#ifdef _WIN32
        MEMORYSTATUSEX mem{};
        mem.dwLength = sizeof(mem);
        if (GlobalMemoryStatusEx(&mem))
            freeMiB = static_cast<qint64>(mem.ullAvailPhys / (1024 * 1024));
#endif
        if (needMiB > 0 && needMiB + 1024 <= freeMiB) {
            p->extraArgs = { "--max-shared-memory", QString::number(needMiB) };
            vlog::line("EpicInstall", s(title) + ": needs a " + std::to_string(needMiB) +
                                      " MiB download cache (Legendary's default is 2048); " +
                                      std::to_string(freeMiB) + " MiB of RAM free -- retrying "
                                      "with --max-shared-memory " + std::to_string(needMiB));
        } else {
            p->extraArgs = { "--enable-reordering" };
            vlog::line("EpicInstall", s(title) + ": needs a " +
                                      (needMiB > 0 ? std::to_string(needMiB) + " MiB"
                                                   : std::string("bigger")) +
                                      " download cache but only " + std::to_string(freeMiB) +
                                      " MiB of RAM is free -- retrying with --enable-reordering, "
                                      "which needs less memory");
        }
        saveEpicPending();
        startEpicJob(p->kind, appName, title, p->basePath, p->percent);
        return;
    }

    if (!ok) {
        // Kept as a paused install with the error on it, so Resume retries
        // from Legendary's resume file rather than starting over.
        p->paused = true;
        QVariantMap row = m_epicInstalls.value(appName).toMap();
        row["state"] = QStringLiteral("paused");
        row["error"] = message;
        row["bytesPerSecond"] = 0;
        setEpicInstallRow(appName, row);
        saveEpicPending();
        return;
    }

    // Done.
    m_epicPending.erase(p);
    saveEpicPending();
    QVariantMap row = m_epicInstalls.value(appName).toMap();
    row["state"] = QStringLiteral("done");
    row["percent"] = 100;
    setEpicInstallRow(appName, row);
    if (kind == Job::Kind::Update) {
        m_epicUpdates.remove(appName);
        emit epicUpdatesChanged();
    }

    // Prerequisites Legendary skipped (-y means "don't run anything"): run
    // them now, as the Epic launcher would. They are the game's own
    // redistributables from its folder, and may ask for elevation.
    if (kind == Job::Kind::Install) {
        for (const legendary::Installed &g : legendary::readInstalled()) {
            if (g.appName != appName || g.prereqInfo.isEmpty()) continue;
            const QString path = g.prereqInfo.value("path").toString();
            const QString args = g.prereqInfo.value("args").toString();
            const QString exe = QDir::toNativeSeparators(QDir(g.installPath).filePath(path));
            if (path.isEmpty() || !QFileInfo(exe).isFile()) {
                vlog::line("EpicInstall", s(title) + ": prerequisites listed (" +
                                          s(g.prereqInfo.value("name").toString()) +
                                          ") but " + s(exe) + " is not there -- skipped");
                break;
            }
            vlog::line("EpicInstall", s(title) + ": running its prerequisites -- " +
                                      s(g.prereqInfo.value("name").toString()) + ": " + s(exe) +
                                      " " + s(args));
#ifdef _WIN32
            const HINSTANCE res = ShellExecuteW(
                nullptr, L"open", reinterpret_cast<const wchar_t *>(exe.utf16()),
                reinterpret_cast<const wchar_t *>(args.utf16()),
                reinterpret_cast<const wchar_t *>(QDir::toNativeSeparators(g.installPath).utf16()),
                SW_SHOWNORMAL);
            const intptr_t code = reinterpret_cast<intptr_t>(res);
            vlog::item("EpicInstall", s(title) + " prerequisites",
                       code > 32 ? vlog::Status::Ok : vlog::Status::Fail,
                       code > 32 ? "started" : "ShellExecute " + std::to_string(code));
#endif
            break;
        }
    }

    vlog::line(kind == Job::Kind::Import ? "EpicImport"
               : kind == Job::Kind::Update ? "EpicUpdate" : "EpicInstall",
               s(title) + ": " + s(Job::kindName(kind)) + " complete -- rescanning");
    // The "done" sweep shows for a moment, then the rescan replaces the card.
    QTimer::singleShot(1500, this, [this, appName]() {
        m_epicInstalls.remove(appName);
        emit epicInstallsChanged();
    });
    loadGames();
}

void VortexBridge::setEpicInstallRow(const QString &appName, const QVariantMap &row) {
    m_epicInstalls[appName] = row;
    emit epicInstallsChanged();
}

void VortexBridge::pauseEpicInstall(QString appName) {
    Job *job = m_epicJobs.value(appName);
    auto p = m_epicPending.find(appName);
    if (!job || p == m_epicPending.end()) return;
    p->paused = true;
    QVariantMap row = m_epicInstalls.value(appName).toMap();
    row["state"] = QStringLiteral("paused");
    row["bytesPerSecond"] = 0;
    setEpicInstallRow(appName, row);
    job->stop(QStringLiteral("paused by the player"));
    saveEpicPending();
}

void VortexBridge::resumeEpicInstall(QString appName) {
    auto p = m_epicPending.find(appName);
    if (p == m_epicPending.end() || m_epicJobs.value(appName)) return;
    vlog::line("EpicInstall", s(p->title) + ": resuming " +
                              s(Job::kindName(static_cast<Job::Kind>(p->kind))) + " at " +
                              QString::number(p->percent, 'f', 1).toStdString() + "% from " +
                              (QFileInfo::exists(legendary::resumeFilePath(appName))
                                   ? "Legendary's resume file"
                                   : std::string("scratch (no resume file -- Legendary "
                                                 "re-checks what is on disk)")));
    startEpicJob(p->kind, appName, p->title, p->basePath, p->percent);
}

void VortexBridge::cancelEpicInstall(QString appName) {
    auto p = m_epicPending.find(appName);
    if (p == m_epicPending.end()) return;
    const EpicPending pending = *p;
    m_epicPending.erase(p);
    saveEpicPending();
    const auto kind = static_cast<Job::Kind>(pending.kind);
    vlog::line("EpicInstall", s(pending.title) + ": cancelling the " + s(Job::kindName(kind)) +
                              " at " + QString::number(pending.percent, 'f', 1).toStdString() +
                              "%");

    // Folder cleanup waits for the process to be gone: its files are open
    // until then.
    const auto cleanup = [this, appName, pending, kind]() {
        runDetached(this, [appName, pending, kind]() {
            if (kind == Job::Kind::Update || kind == Job::Kind::Repair) {
                // The game is already there; an update stopped half-way is
                // finished by the next update, so nothing is deleted.
                vlog::line("EpicInstall", s(pending.title) + ": update cancelled -- the game "
                                          "may need it finished before it plays; nothing deleted");
                return;
            }
            if (QFile::remove(legendary::resumeFilePath(appName)))
                vlog::line("EpicInstall", s(pending.title) + ": deleted Legendary's resume file");
            // Only folders that appeared since the install started, and that
            // no installed game lives in.
            QSet<QString> installedDirs;
            for (const legendary::Installed &g : legendary::readInstalled())
                installedDirs.insert(QDir::cleanPath(g.installPath).toLower());
            for (const QString &name : subfolders(pending.basePath)) {
                if (pending.foldersBefore.contains(name)) continue;
                const QString dir = QDir(pending.basePath).filePath(name);
                if (installedDirs.contains(QDir::cleanPath(dir).toLower())) continue;
                const bool removed = QDir(dir).removeRecursively();
                vlog::item("EpicInstall", s(pending.title), removed ? vlog::Status::Ok
                                                                    : vlog::Status::Fail,
                           (removed ? "deleted partial download " : "could not delete ") +
                               s(QDir::toNativeSeparators(dir)));
            }
            if (subfolders(pending.basePath).isEmpty() && pending.foldersBefore.isEmpty() &&
                QDir().rmdir(pending.basePath))
                vlog::line("EpicInstall", "removed the empty " +
                                          s(QDir::toNativeSeparators(pending.basePath)));
        });
    };

    if (Job *job = m_epicJobs.value(appName)) {
        connect(job, &Job::finished, this, [cleanup](const QString &, bool, bool, const QString &) {
            cleanup();
        });
        job->stop(QStringLiteral("cancelled by the player"));
    } else {
        m_epicInstalls.remove(appName);
        emit epicInstallsChanged();
        cleanup();
    }
}

void VortexBridge::updateEpicGame(QString appName) {
    if (m_epicJobs.value(appName) || m_epicPending.contains(appName)) return;
    const QString title = epicTitleFor(appName);
    vlog::line("EpicUpdate", s(title) + " (" + s(appName) + "): updating to " +
                             s(m_epicUpdates.value(appName).toString()));
    EpicPending pending;
    pending.kind = static_cast<int>(Job::Kind::Update);
    pending.title = title;
    m_epicPending[appName] = pending;
    startEpicJob(pending.kind, appName, title, QString(), 0);
}

void VortexBridge::checkEpicUpdates() {
    if (!legendary::available() || !m_epicSignedIn || m_epicUpdateCheckInFlight) return;
    if (!legendary::hasStoredSession() || legendary::readInstalled().isEmpty()) return;
    if (!m_epicJobs.isEmpty()) return;   // its lock would make the install fail
    constexpr qint64 kMinIntervalMs = 30 * 60 * 1000;
    if (m_epicUpdateClock.isValid() && m_epicUpdateClock.elapsed() < kMinIntervalMs) return;
    m_epicUpdateCheckInFlight = true;
    m_epicUpdateClock.start();

    auto mutex = m_legendaryMutex;
    runDetached(this, [this, mutex]() {
        legendary::Result r;
        {
            std::lock_guard<std::mutex> lock(*mutex);
            r = legendary::run({ "list-installed", "--check-updates", "--csv" }, 2 * 60 * 1000,
                               "update check");
        }
        QVariantMap updates;
        if (r.ok) {
            // App name, App title, Installed version, Available version,
            // Update available, Install size, Install path, Platform
            const QStringList lines = QString::fromUtf8(r.out).split('\n', Qt::SkipEmptyParts);
            for (int i = 1; i < lines.size(); ++i) {
                const QStringList f = parseCsvLine(lines[i].trimmed());
                if (f.size() < 5) continue;
                if (f[4].compare("True", Qt::CaseInsensitive) == 0) {
                    updates[f[0]] = f[3];
                    vlog::item("EpicUpdate", s(f[1]), vlog::Status::Ok,
                               "update available: " + s(f[2]) + " -> " + s(f[3]));
                }
            }
            vlog::line("EpicUpdate", std::to_string(updates.size()) + " update(s) available");
        }
        QMetaObject::invokeMethod(this, [this, updates, ok = r.ok]() {
            m_epicUpdateCheckInFlight = false;
            if (!ok) return;
            m_epicUpdates = updates;
            emit epicUpdatesChanged();
        }, Qt::QueuedConnection);
    });
}

// ─────────────────────────────────────────────────────────────────────────────
// Epic Games Launcher installs Legendary can take over
// ─────────────────────────────────────────────────────────────────────────────

void VortexBridge::refreshEpicImportable() {
    QVariantList rows;
    if (legendary::available() && m_epicSignedIn) {
        QSet<QString> managed;
        for (const legendary::Installed &g : legendary::readInstalled())
            managed.insert(g.appName);
        for (const EpicGame &g : read_installed_epic_games()) {
            const QString app = QString::fromStdString(g.appName);
            if (managed.contains(app)) continue;
            QVariantMap row;
            row["appName"] = app;
            row["name"] = QString::fromStdString(g.displayName);
            row["path"] = QString::fromStdString(g.installDir.u8string());
            rows << row;
        }
    }
    if (rows.size() != m_epicImportable.size())
        vlog::line("EpicImport", std::to_string(rows.size()) +
                                 " Epic launcher game(s) Legendary could manage");
    m_epicImportable = rows;
    emit epicImportableChanged();
}

void VortexBridge::importEpicLauncherGames() {
    if (m_epicImportable.isEmpty() || !legendary::available()) return;
    const QVariantList games = m_epicImportable;
    vlog::phase("Epic import", static_cast<int>(games.size()));
    auto mutex = m_legendaryMutex;
    runDetached(this, [this, games, mutex]() {
        int ok = 0, failed = 0;
        QElapsedTimer clock;
        clock.start();
        for (const QVariant &v : games) {
            const QVariantMap g = v.toMap();
            const QString name = g.value("name").toString();
            legendary::Result r;
            {
                std::lock_guard<std::mutex> lock(*mutex);
                r = legendary::run({ "-y", "import", g.value("appName").toString(),
                                     g.value("path").toString() },
                                   10 * 60 * 1000, "import " + name);
            }
            (r.ok ? ok : failed)++;
            vlog::item("EpicImport", s(name), r.ok ? vlog::Status::Ok : vlog::Status::Fail,
                       r.ok ? "now managed by Legendary (updates and uninstall from Vortex)"
                            : s(r.errorLine()));
        }
        vlog::phase_done("Epic import", clock.elapsed() / 1000.0, ok, 0, 0, failed);
        QMetaObject::invokeMethod(this, [this]() {
            refreshEpicImportable();
            m_epicUpdateClock.invalidate();
            loadGames();
        }, Qt::QueuedConnection);
    });
}

// ─────────────────────────────────────────────────────────────────────────────
// Downloads that survive a restart
// ─────────────────────────────────────────────────────────────────────────────
// Kept beside Legendary's state, not in the build folder: the half-downloaded
// files and resume file are Legendary's, which every build shares.

void VortexBridge::saveEpicPending() const {
    QJsonArray list;
    for (auto it = m_epicPending.begin(); it != m_epicPending.end(); ++it) {
        QJsonObject o;
        o["appName"]  = it.key();
        o["kind"]     = it->kind;
        o["title"]    = it->title;
        o["basePath"] = it->basePath;
        o["percent"]  = it->percent;
        o["foldersBefore"] = QJsonArray::fromStringList(it->foldersBefore);
        o["extraArgs"] = QJsonArray::fromStringList(it->extraArgs);
        list << o;
    }
    QDir().mkpath(legendary::configDir());
    QSaveFile file(legendary::configDir() + "/vortex_pending.json");
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(list).toJson(QJsonDocument::Indented));
        file.commit();
    }
}

void VortexBridge::loadEpicPending() {
    QFile file(legendary::configDir() + "/vortex_pending.json");
    if (!file.open(QIODevice::ReadOnly)) return;
    for (const QJsonValue &v : QJsonDocument::fromJson(file.readAll()).array()) {
        const QJsonObject o = v.toObject();
        const QString app = o.value("appName").toString();
        if (app.isEmpty()) continue;
        EpicPending p;
        p.kind     = o.value("kind").toInt();
        p.title    = o.value("title").toString(app);
        p.basePath = o.value("basePath").toString();
        p.percent  = o.value("percent").toDouble();
        p.paused   = true;
        for (const QJsonValue &f : o.value("foldersBefore").toArray())
            p.foldersBefore << f.toString();
        for (const QJsonValue &a : o.value("extraArgs").toArray())
            p.extraArgs << a.toString();
        m_epicPending[app] = p;

        QVariantMap row;
        row["state"]   = QStringLiteral("paused");
        row["percent"] = static_cast<int>(p.percent);
        row["kind"]    = Job::kindName(static_cast<Job::Kind>(p.kind));
        row["done"] = row["total"] = 0;
        row["bytesPerSecond"] = 0;
        row["secondsLeft"] = 0;
        m_epicInstalls[app] = row;
        vlog::line("EpicInstall", s(p.title) + ": " + s(row["kind"].toString()) +
                                  " left paused at " +
                                  QString::number(p.percent, 'f', 1).toStdString() +
                                  "% last time -- Resume is offered");
    }
}

// ─────────────────────────────────────────────────────────────────────────────
// Epic's own playtime
// ─────────────────────────────────────────────────────────────────────────────
// Legendary has no playtime command, but hands out a short-lived bearer token
// for the signed-in account (get-token --bearer). That token is registered
// with the log redactor, used for one GET to Epic's library service, and
// dropped; it is never written anywhere.
//
// Each installed game's figure is imported once as its starting playtime
// through import_steam_baseline(), whose rules are store-neutral: a game with
// no row starts at Epic's total; one Vortex already tracked, with no
// baseline, gets the part Epic saw and Vortex did not (Epic counts the
// sessions Vortex launched too, since they all go through Epic or Legendary).

void VortexBridge::importEpicPlaytime() {
    if (!legendary::available() || !m_epicSignedIn || m_epicPlaytimeInFlight) return;
    if (!legendary::hasStoredSession()) return;
    constexpr qint64 kMinIntervalMs = 60 * 60 * 1000;
    if (m_epicPlaytimeClock.isValid() && m_epicPlaytimeClock.elapsed() < kMinIntervalMs) return;
    m_epicPlaytimeInFlight = true;
    m_epicPlaytimeClock.start();

    // Keys worked out here, on the thread that owns the rows.
    QHash<QString, QPair<QString, QString>> targets;   // app -> (key, name)
    for (const BridgeGame &bg : m_internalGames)
        if (bg.source == "Epic" && !bg.epicAppName.empty())
            targets.insert(QString::fromStdString(bg.epicAppName),
                           { QString::fromStdString(makePtKey(bg)),
                             QString::fromStdString(bg.name) });

    auto mutex = m_legendaryMutex;
    runDetached(this, [this, targets, mutex]() {
        legendary::Result r;
        {
            std::lock_guard<std::mutex> lock(*mutex);
            r = legendary::run({ "get-token", "--bearer", "--json" }, 60000,
                               "bearer token for playtime");
        }
        QHash<QString, qint64> playtime;
        bool ok = false;
        if (r.ok) {
            const QJsonObject token = QJsonDocument::fromJson(r.out).object();
            const QString access  = token.value("access_token").toString();
            const QString account = token.value("account_id").toString();
            vlog::add_secret(s(access));
            if (!access.isEmpty() && !account.isEmpty()) {
                try {
                    const std::string body = https_get(
                        L"library-service.live.use1a.on.epicgames.com",
                        (L"/library/api/public/playtime/account/" + account.toStdWString() + L"/all"),
                        L"Authorization: bearer " + access.toStdWString() + L"\r\n");
                    for (const QJsonValue &v :
                         QJsonDocument::fromJson(QByteArray::fromStdString(body)).array()) {
                        const QJsonObject o = v.toObject();
                        const QString app = o.value("artifactId").toString();
                        const qint64 secs = static_cast<qint64>(o.value("totalTime").toDouble());
                        if (!app.isEmpty() && secs > 0) playtime.insert(app, secs);
                    }
                    ok = true;
                    vlog::line("EpicPlaytime", "Epic reports playtime for " +
                                               std::to_string(playtime.size()) + " games");
                } catch (const std::exception &e) {
                    vlog::item("EpicPlaytime", "library service", vlog::Status::Fail, e.what());
                }
            } else {
                vlog::item("EpicPlaytime", "bearer token", vlog::Status::Fail,
                           "Legendary's answer had no token or account id");
            }
        }

        int imported = 0;
        for (auto it = targets.begin(); it != targets.end(); ++it) {
            const qint64 secs = playtime.value(it.key(), 0);
            if (secs <= 0) continue;
            if (import_steam_baseline(s(it.value().first), s(it.value().second), secs)) {
                ++imported;
                vlog::item("EpicPlaytime", s(it.value().second), vlog::Status::Ok,
                           "Epic's " + vlog::duration(secs) + " imported as its starting "
                           "playtime (" + s(it.value().first) + ")");
            }
        }
        if (ok)
            vlog::line("EpicPlaytime", std::to_string(imported) + " installed game(s) imported, " +
                                       std::to_string(targets.size() - imported) +
                                       " already had a baseline or no Epic time");

        QMetaObject::invokeMethod(this, [this, playtime, ok, imported]() {
            m_epicPlaytimeInFlight = false;
            if (!ok) return;
            m_epicPlaytime = playtime;
            rebuildOwnedEpicGames();
            if (imported > 0) refreshGameList();
        }, Qt::QueuedConnection);
    });
}
