#ifndef LEGENDARY_RUNNER_H
#define LEGENDARY_RUNNER_H

// Everything Vortex knows about Legendary (legendary-gl/legendary, GPLv3), the
// open-source Epic Games Store client it ships beside the exe in
// tools/legendary/. Legendary is run as a separate process and never linked,
// and this file is the only place that knows its command line, its output and
// its files -- so a Legendary release that changes any of them is fixed here.
//
// Legendary keeps its state in LEGENDARY_CONFIG_PATH, which Vortex points at
// %APPDATA%\VortexLauncher\legendary: one folder every build shares, as the
// Epic sign-in cookies are, so an install made from the debug build is the
// same install the release build sees. Its refresh token lives there too
// (user.json), which Legendary reads and refreshes itself; Vortex never reads
// a token out of it.
//
// Every call is logged under [Legendary]: the arguments (secrets redacted),
// how long it took, the exit code, and stderr's last lines when it fails.

#include "epic_manager.h"

#include <QByteArray>
#include <QDateTime>
#include <QElapsedTimer>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>

#include <vector>

namespace legendary {

// The pinned release this build ships. Recorded with the binary's SHA-256 in
// tools/legendary/VERSION.txt; logged at startup with what is on disk.
inline constexpr const char *kPinnedVersion = "0.21.1";

QString exePath();      // <app dir>\tools\legendary\legendary.exe
QString configDir();    // %APPDATA%\VortexLauncher\legendary
QString rawLogDir();    // <app dir>\logs\legendary
bool    available();    // the exe is there

// One finished run.
struct Result {
    bool       ok       = false;  // exit code 0
    bool       missing  = false;  // no legendary.exe
    bool       timedOut = false;
    int        exitCode = -1;
    QByteArray out;               // stdout: JSON for --json commands
    QByteArray err;               // stderr: Legendary's log lines
    qint64     ms       = 0;
    // The last ERROR/CRITICAL line of stderr, else its last line: what to
    // show the user when ok is false.
    QString    errorLine() const;
};

// Runs Legendary with args and waits for it, up to timeoutMs. Blocking, so
// only off the UI thread. what names the call in the log ("owned list").
// Arguments that are credentials go in secretArgs: they are passed through
// unchanged but registered with vlog::add_secret() first, so neither the
// command line logged here nor anything Legendary prints shows them.
Result run(const QStringList &args, int timeoutMs, const QString &what,
           const QStringList &secretArgs = {});

// The environment every Legendary process gets: LEGENDARY_CONFIG_PATH, and
// UTF-8 unbuffered output so progress lines arrive as they are printed.
QProcessEnvironment environment();

// Logged once per launcher run: where the exe and config are, its version
// against the pinned one, and whether an account is signed in.
void logStartupState();

// ── Files Legendary keeps ───────────────────────────────────────────────────
// Read straight off disk rather than through a process: installed.json is a
// few KB and is wanted on every library scan.

struct Installed {
    QString appName;
    QString title;
    QString installPath;
    QString executable;      // relative to installPath
    QString version;
    qint64  installSize = 0;
    bool    isDlc = false;
    bool    needsVerification = false;
    QJsonObject prereqInfo;  // {ids, name, path, args} or empty
};

// installed.json. Empty when there is none, or it does not parse (logged).
QList<Installed> readInstalled();

// metadata\<appName>.json: Legendary's copy of the catalog entry, which
// carries the namespace and catalog id the Epic launcher's URIs want, the
// key art and the store slug. Empty when Legendary has not seen the game.
QJsonObject readGameMetadata(const QString &appName);

// readInstalled() as EpicGame rows (viaLegendary set), DLC left out, the
// namespace and catalog id filled in from the metadata where it has them.
std::vector<EpicGame> installedGames();

// Whether an `auth` run actually signed in. Legendary exits 0 even when Epic
// refuses ("Login attempt failed"), so the exit code alone says nothing:
// this also wants no failure line and a session stored afterwards.
bool signInSucceeded(const Result &r);

// True when user.json has a session in it. Says nothing about whether Epic
// still accepts it -- only run() of a command that signs in can tell.
bool hasStoredSession();

// An Epic authorization code in text, or "": the bare code (32 hex
// characters, quotes allowed), or Epic's redirect page as a browser copies
// it -- JSON, with or without a "Pretty-print" line above it.
QString extractAuthCode(const QString &text);

// Watches the clipboard for an Epic authorization code while the browser
// sign-in waits: the player copies Epic's code page and the sign-in carries
// on with nothing pasted. Only clipboard changes after setActive(true) count,
// so a stale code left there earlier is never used; text that holds no code
// is ignored and never logged. On a code it switches itself off, emits
// codeFound(), and clears the clipboard of it -- a one-use credential has no
// business staying there -- unless something else was copied meanwhile.
class ClipboardCodeWatcher : public QObject {
    Q_OBJECT
public:
    explicit ClipboardCodeWatcher(QObject *parent = nullptr);
    void setActive(bool on);
    bool isActive() const { return static_cast<bool>(m_connection); }

signals:
    void codeFound(const QString &code);

private:
    QMetaObject::Connection m_connection;
};

// The resume file Legendary keeps while a download is incomplete
// (tmp\<appName>.resume). Deleting it makes the next install start over.
QString resumeFilePath(const QString &appName);

// One line of Legendary's download progress, as its downloader prints it:
//   = Progress: 12.34% (123/1000), Running for 00:01:02, ETA: 00:07:45
//    - Downloaded: 512.00 MiB, Written: 1024.00 MiB
//    + Download	- 25.10 MiB/s (raw) / 40.00 MiB/s (decompressed)
// Each call updates the fields its line carries; returns false for a line
// that is none of these.
struct Progress {
    double  percent = -1;         // of this run
    qint64  etaSeconds = -1;
    double  downloadedMiB = 0;
    double  writtenMiB = 0;
    double  rawMiBps = 0;
    double  installSizeMiB = 0;   // "Install size: …" at the start of a run
    double  downloadSizeMiB = 0;  // "Download size: …" -- what is left to fetch
};
bool parseProgressLine(const QString &line, Progress &p);

// ── Long operations ─────────────────────────────────────────────────────────
// An install, update or import: a Legendary process that runs for minutes or
// hours, reports progress, and can be stopped at any moment.
//
// The process and every downloader worker it starts run inside one Windows
// job object created with KILL_ON_JOB_CLOSE. Stopping the job is how a
// download is paused or cancelled -- Legendary keeps its resume file, so the
// same command picks up where it stopped -- and if Vortex itself exits or
// crashes the job handle closes and nothing is left downloading in the
// background.
//
// Legendary's full stdout and stderr, run with -v, go to
// logs\legendary\<appName>-<yyyyMMdd-HHmmss>.log through vlog::redact_text();
// the newest 20 of those files are kept.
class Job : public QObject {
    Q_OBJECT
public:
    enum class Kind { Install, Update, Import, Repair };

    Job(Kind kind, QString appName, QString title, QStringList args,
        QObject *parent = nullptr);
    ~Job() override;

    // Starts the process. False (and finished() not emitted) when it could
    // not be started; why is logged.
    bool start();
    // Kills the job: every process in it, at once. finished() follows with
    // stopped=true.
    void stop(const QString &why);

    Kind    kind()     const { return m_kind; }
    QString appName()  const { return m_appName; }
    QString title()    const { return m_title; }
    QString logFile()  const { return m_logFile; }
    qint64  pid()      const;
    const Progress &progress() const { return m_progress; }
    static QString kindName(Kind kind);

signals:
    // Every parsed progress line.
    void progressed(const QString &appName);
    // ok: exit 0. stopped: stop() was called. message: the error line, or
    // Legendary's own "Finished installation" line.
    void finished(const QString &appName, bool ok, bool stopped, const QString &message);

private:
    void onOutput(QProcess::ProcessChannel channel);
    void onFinished(int exitCode, QProcess::ExitStatus status);
    void writeRaw(const QByteArray &bytes);

    Kind        m_kind;
    QString     m_appName;
    QString     m_title;
    QStringList m_args;
    QProcess   *m_process = nullptr;
    void       *m_jobHandle = nullptr;  // HANDLE
    QString     m_logFile;
    QByteArray  m_partial[2];           // unterminated output per channel
    QStringList m_errorLines;           // ERROR/CRITICAL lines seen
    // The Python exception that ended the run ("MemoryError: ..."), when it
    // crashed: it says why, where PyInstaller's closing "Failed to execute
    // script" line only says that it did.
    QString     m_exceptionLine;
    QString     m_lastLine;
    QString     m_doneLine;
    Progress    m_progress;
    bool        m_stopping = false;
    QString     m_stopWhy;
    QElapsedTimer m_clock;
};

} // namespace legendary

#endif // LEGENDARY_RUNNER_H
