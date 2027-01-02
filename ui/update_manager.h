#pragma once

#include "update_feed.h"

#include <QElapsedTimer>
#include <QFile>
#include <QObject>
#include <QPointer>
#include <QTimer>

#include <functional>

class QNetworkAccessManager;
class QNetworkReply;

// Updates to Vortex itself: asks GitHub whether there is a newer release,
// downloads and checks it when the user says so, and as the launcher closes
// hands over to VortexUpdater.exe, which runs the installer
// (source/updater_main.cpp). QML has it as `updates`.
//
// Everything it keeps is in its own folder, %LOCALAPPDATA%\VortexLauncher\Updates,
// never beside the exe, so nothing here can end up in a release.
class UpdateManager : public QObject {
    Q_OBJECT
    // Only an installed copy updates itself. When it cannot, why not.
    Q_PROPERTY(bool    supported         READ supported         CONSTANT)
    Q_PROPERTY(QString unsupportedReason READ unsupportedReason CONSTANT)
    Q_PROPERTY(bool    autoCheck         READ autoCheck WRITE setAutoCheck NOTIFY autoCheckChanged)

    // "idle", "checking", "available", "downloading", "verifying", "ready",
    // "closing" or "failed".
    Q_PROPERTY(QString phase        READ phase        NOTIFY changed)
    Q_PROPERTY(QString version      READ version      NOTIFY changed)
    Q_PROPERTY(QString notes        READ notes        NOTIFY changed)
    // Whether the notice may come up by itself: not for a version the user
    // ignored, only in Settings.
    Q_PROPERTY(bool    announce     READ announce     NOTIFY changed)
    Q_PROPERTY(double  downloadSize READ downloadSize NOTIFY changed)
    Q_PROPERTY(double  received     READ received     NOTIFY progressChanged)
    Q_PROPERTY(double  progress     READ progress     NOTIFY progressChanged)   // 0..1
    // The connection dropped and it is about to try again.
    Q_PROPERTY(bool    reconnecting READ reconnecting NOTIFY changed)
    // "Later" was picked: it installs as Vortex closes.
    Q_PROPERTY(bool    installsOnClose READ installsOnClose NOTIFY changed)
    // What went wrong, in "failed", and what the last check found.
    Q_PROPERTY(QString error        READ error        NOTIFY changed)
    Q_PROPERTY(QString checkResult  READ checkResult  NOTIFY changed)
    Q_PROPERTY(bool    checkFailed  READ checkFailed  NOTIFY changed)
    // Set on the first start after an update, until the notice is dismissed.
    Q_PROPERTY(QString updatedTo    READ updatedTo    NOTIFY changed)
    Q_PROPERTY(QString updatedNotes READ updatedNotes NOTIFY changed)

public:
    struct Config {
        QString    currentVersion;
        QString    appDir;
        QString    folder;             // where downloads and state are kept
        QUrl       feed;               // the latest release, as GitHub's API gives it
        QByteArray publicKey;
        bool       allowHttp = false;  // the tests' own server
        bool       allowUninstalled = false;
        int        stallTimeoutMs = 30000;
        int        retryDelayMs = 2000;   // the first; each one after is longer
        int        maxRetries = 5;
        // Free bytes on the drive holding a path; the tests lie about it.
        std::function<qint64(const QString &)> freeBytes;
        // Settings, which VortexBridge keeps.
        bool       autoCheck = true;
        QString    skippedVersion;
        std::function<void(bool)>            saveAutoCheck;
        std::function<void(const QString &)> saveSkipped;
    };
    // The one the launcher runs with. A build with VORTEX_TEST_NAME takes the
    // folder, the feed and the key from the environment instead.
    static Config launcherConfig();

    explicit UpdateManager(Config config, QObject *parent = nullptr);
    ~UpdateManager() override;

    bool    supported() const { return m_unsupported.isEmpty(); }
    QString unsupportedReason() const { return m_unsupported; }
    bool    autoCheck() const { return m_config.autoCheck; }
    void    setAutoCheck(bool on);
    QString phase() const { return m_phase; }
    QString version() const { return m_version; }
    QString notes() const { return m_notes; }
    bool    announce() const { return m_announce; }
    double  downloadSize() const { return static_cast<double>(m_package.size); }
    double  received() const { return static_cast<double>(m_received); }
    double  progress() const;
    bool    reconnecting() const { return m_reconnecting; }
    bool    installsOnClose() const { return m_exit != Exit::Nothing; }
    QString error() const { return m_error; }
    QString checkResult() const { return m_checkResult; }
    bool    checkFailed() const { return m_checkFailed; }
    QString updatedTo() const { return m_updatedTo; }
    QString updatedNotes() const { return m_updatedNotes; }

    // Once, when the library is up: how the last update went, then the first
    // check. Safe to call again.
    Q_INVOKABLE void start();
    // The Check now button. Says what it found in checkResult.
    Q_INVOKABLE void check() { beginCheck(true); }
    Q_INVOKABLE void install();
    // Quiet until the next start, or for good for this version.
    Q_INVOKABLE void ignore(bool never);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void retry();
    Q_INVOKABLE void restartNow();
    Q_INVOKABLE void later();
    Q_INVOKABLE void discard();          // not installing it after all
    Q_INVOKABLE void dismiss();          // the "failed" and "updated" notices

    // For main(), after the event loop has ended. Whether an update is to be
    // installed now, and starting VortexUpdater.exe to do it. False from the
    // second leaves the launcher closing as it always does.
    bool shouldInstall() const;
    bool startUpdater(bool runInTray);
    // The launcher is coming back by itself, so games still running are handed
    // over to it rather than recorded as finished.
    bool restarting() const { return m_exit == Exit::Restart; }
    // Windows is shutting down or signing out: no time to install anything.
    void setSessionEnding() { m_sessionEnding.start(); }

signals:
    void changed();
    void progressChanged();
    void autoCheckChanged();
    // restartNow(), with everything ready: close the launcher.
    void quitRequested();

private:
    enum class Exit { Nothing, Restart, Later };
    struct Pending;

    QString path(const QString &name) const;
    void setPhase(const QString &phase);
    void fail(const QString &why);

    // Checking
    void beginCheck(bool manual);
    void fetch(const QUrl &url, qint64 limit, std::function<void(QByteArray)> then);
    void onRelease(const QByteArray &body);
    void onManifest(const UpdateRelease &release, const QByteArray &json, const QByteArray &sig);
    void endCheck(const QString &result, bool failed);
    void offer(const UpdateManifest &manifest, const QString &notes);

    // Downloading
    void beginDownload();
    void request();
    void onHeaders();
    void onData();
    void onFinished();
    void connectionLost();
    void verify();
    void onVerified(int outcome);
    QString partPath() const;
    QString setupPath() const;
    QString roomProblem(qint64 have) const;

    // State kept across starts
    void readPending();
    void restoreReady();
    void savePending(const QString &phase) const;
    void clearFolder(const QStringList &keep = {}) const;

    Config                 m_config;
    QString                m_unsupported;
    QString                m_phase = QStringLiteral("idle");
    QString                m_version;
    QString                m_notes;
    QString                m_error;
    QString                m_checkResult;
    QString                m_updatedTo;
    QString                m_updatedNotes;
    QString                m_ignored;        // until the next start
    QString                m_blocked;        // installed, and came out as another version
    bool                   m_announce = false;
    bool                   m_checkFailed = false;
    bool                   m_started = false;
    bool                   m_manual = false;
    bool                   m_restored = false;
    bool                   m_restoring = false;   // hashing one from an earlier start
    bool                   m_downloadAfterCheck = false;
    // Since when. A shutdown another app calls off must not hold for good.
    QElapsedTimer          m_sessionEnding;
    Exit                   m_exit = Exit::Nothing;

    UpdatePackage          m_package;
    QUrl                   m_url;
    QByteArray             m_manifestJson;
    QByteArray             m_manifestSig;
    QByteArray             m_nextJson;       // the check in progress's
    qint64                 m_received = 0;
    qint64                 m_receivedAtRetry = 0;
    int                    m_retries = 0;
    bool                   m_reconnecting = false;
    bool                   m_redownloaded = false;
    bool                   m_headersSeen = false;
    bool                   m_acceptBody = false;
    int                    m_generation = 0;   // outdates a hash still being worked out

    QNetworkAccessManager *m_network = nullptr;
    QPointer<QNetworkReply> m_reply;
    QFile                  m_part;
    QTimer                 m_recheck;
    QTimer                 m_retryTimer;
    QElapsedTimer          m_sinceProgress;
};
