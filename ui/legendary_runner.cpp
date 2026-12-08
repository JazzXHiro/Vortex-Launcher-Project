#include "legendary_runner.h"

#include "vortex_log.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QGuiApplication>
#include <QTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>
#endif

namespace legendary {

namespace {

QString nativePath(const QString &path) { return QDir::toNativeSeparators(path); }

std::string s(const QString &q) { return q.toStdString(); }

// The command line as the log shows it: quoted where it has a space, every
// secret already registered so redact() takes it out.
QString printable(const QStringList &args) {
    QStringList out;
    for (const QString &a : args)
        out << (a.contains(' ') ? '"' + a + '"' : a);
    return out.join(' ');
}

QStringList lastLines(const QByteArray &bytes, int count) {
    QStringList lines = QString::fromUtf8(bytes).split(QRegularExpression("[\r\n]+"),
                                                       Qt::SkipEmptyParts);
    while (lines.size() > count) lines.removeFirst();
    return lines;
}

#ifdef _WIN32
// Console-less, and (for jobs) suspended until it is in the job object.
void noWindow(QProcess::CreateProcessArguments *args) {
    args->flags |= CREATE_NO_WINDOW;
}
void noWindowSuspended(QProcess::CreateProcessArguments *args) {
    args->flags |= CREATE_NO_WINDOW | CREATE_SUSPENDED;
}

// Resumes every thread of a process created suspended. QProcess does not
// hand back the main thread's handle, so they are found by owner pid.
int resumeProcess(DWORD pid) {
    int resumed = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    THREADENTRY32 te{};
    te.dwSize = sizeof(te);
    for (BOOL more = Thread32First(snap, &te); more; more = Thread32Next(snap, &te)) {
        if (te.th32OwnerProcessID != pid) continue;
        HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME, FALSE, te.th32ThreadID);
        if (!thread) continue;
        if (ResumeThread(thread) != static_cast<DWORD>(-1)) ++resumed;
        CloseHandle(thread);
    }
    CloseHandle(snap);
    return resumed;
}
#endif

// Keeps the newest kKeep raw logs.
void pruneRawLogs() {
    constexpr int kKeep = 20;
    QDir dir(rawLogDir());
    const QFileInfoList files =
        dir.entryInfoList({ "*.log" }, QDir::Files, QDir::Time);   // newest first
    for (int i = kKeep; i < files.size(); ++i)
        QFile::remove(files[i].absoluteFilePath());
}

} // namespace

// ── Paths ───────────────────────────────────────────────────────────────────

QString exePath() {
    return nativePath(QCoreApplication::applicationDirPath() +
                      "/tools/legendary/legendary.exe");
}

QString configDir() {
    QString appData = qEnvironmentVariable("APPDATA");
    if (appData.isEmpty()) appData = QDir::homePath() + "/AppData/Roaming";
    return nativePath(appData + "/VortexLauncher/legendary");
}

QString rawLogDir() {
    return nativePath(QCoreApplication::applicationDirPath() + "/logs/legendary");
}

bool available() { return QFileInfo(exePath()).isFile(); }

QProcessEnvironment environment() {
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("LEGENDARY_CONFIG_PATH", configDir());
    env.insert("PYTHONIOENCODING", "utf-8");
    env.insert("PYTHONUTF8", "1");
    env.insert("PYTHONUNBUFFERED", "1");
    return env;
}

QString Result::errorLine() const {
    const QStringList lines = lastLines(err, 200);
    for (int i = lines.size() - 1; i >= 0; --i)
        if (lines[i].contains("ERROR") || lines[i].contains("CRITICAL"))
            return lines[i].trimmed();
    if (timedOut) return QStringLiteral("timed out");
    if (missing)  return QStringLiteral("legendary.exe is missing");
    return lines.isEmpty() ? QStringLiteral("exit code %1, no output").arg(exitCode)
                           : lines.last().trimmed();
}

// ── One-shot runs ───────────────────────────────────────────────────────────

Result run(const QStringList &args, int timeoutMs, const QString &what,
           const QStringList &secretArgs) {
    Result r;
    for (const QString &secret : secretArgs)
        vlog::add_secret(s(secret));
    const std::string label = s(what);

    if (!available()) {
        r.missing = true;
        vlog::item("Legendary", label, vlog::Status::Fail,
                   "legendary.exe not found at " + s(exePath()) +
                   " -- Epic sign-in, installs and updates are unavailable");
        return r;
    }

    QDir().mkpath(configDir());
    QProcess process;
    process.setProgram(exePath());
    process.setArguments(args);
    process.setProcessEnvironment(environment());
    process.setWorkingDirectory(configDir());
#ifdef _WIN32
    process.setCreateProcessArgumentsModifier(noWindow);
#endif

    vlog::line("Legendary", label + ": legendary " + s(printable(args)));
    QElapsedTimer clock;
    clock.start();
    process.start();
    if (!process.waitForStarted(10000)) {
        r.ms = clock.elapsed();
        vlog::item("Legendary", label, vlog::Status::Fail,
                   "could not start legendary.exe: " + s(process.errorString()));
        return r;
    }
    process.closeWriteChannel();   // a prompt reads EOF and fails, never hangs
    if (!process.waitForFinished(timeoutMs)) {
        r.timedOut = true;
        process.kill();
        process.waitForFinished(3000);
    }
    r.ms  = clock.elapsed();
    r.out = process.readAllStandardOutput();
    r.err = process.readAllStandardError();
    r.exitCode = process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
    r.ok = !r.timedOut && r.exitCode == 0;

    const std::string took = std::to_string(r.ms) + " ms";
    if (r.ok) {
        vlog::item("Legendary", label, vlog::Status::Ok,
                   "exit 0 in " + took + ", " + std::to_string(r.out.size()) +
                   " bytes of output");
    } else {
        std::string detail = r.timedOut
            ? "timed out after " + std::to_string(timeoutMs / 1000) + "s -- killed"
            : (process.exitStatus() == QProcess::CrashExit
                   ? std::string("crashed")
                   : "exit " + std::to_string(r.exitCode)) + " after " + took;
        vlog::item("Legendary", label, vlog::Status::Fail, detail);
        for (const QString &line : lastLines(r.err, 6))
            vlog::line("Legendary", "  stderr: " + s(line));
    }
    return r;
}

void logStartupState() {
    if (!available()) {
        vlog::line("Legendary", "not bundled: no " + s(exePath()) +
                                " -- Epic games still list and launch through the "
                                "Epic Games Launcher; sign-in and installs are off");
        return;
    }
    QFile exe(exePath());
    QString hash;
    if (exe.open(QIODevice::ReadOnly)) {
        QCryptographicHash sha(QCryptographicHash::Sha256);
        sha.addData(&exe);
        hash = QString::fromLatin1(sha.result().toHex());
    }
    QString pinnedHash;
    QFile versionFile(QFileInfo(exePath()).absolutePath() + "/VERSION.txt");
    if (versionFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        const QRegularExpression re("sha256:\\s*([0-9a-fA-F]{64})");
        const auto m = re.match(QString::fromUtf8(versionFile.readAll()));
        if (m.hasMatch()) pinnedHash = m.captured(1).toLower();
    }
    vlog::line("Legendary", "exe " + s(exePath()) + " (sha256 " + s(hash.left(16)) + "…, " +
                            (pinnedHash.isEmpty() ? std::string("no VERSION.txt to check against")
                             : pinnedHash == hash ? "matches pinned " + std::string(kPinnedVersion)
                                                  : "DOES NOT match pinned " +
                                                        std::string(kPinnedVersion)) + ")");
    vlog::line("Legendary", "config " + s(configDir()) + ", " +
                            (hasStoredSession() ? "a session is stored"
                                                : "no session stored (not signed in)") +
                            ", " + std::to_string(readInstalled().size()) +
                            " installs in installed.json");
}

// ── Files ───────────────────────────────────────────────────────────────────

QList<Installed> readInstalled() {
    QList<Installed> list;
    QFile file(configDir() + "/installed.json");
    if (!file.exists()) return list;
    if (!file.open(QIODevice::ReadOnly)) {
        vlog::line("Legendary", "could not open installed.json: " + s(file.errorString()));
        return list;
    }
    QJsonParseError error{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &error);
    if (!doc.isObject()) {
        vlog::line("Legendary", "installed.json does not parse (" + s(error.errorString()) +
                                ") -- treating Legendary as having no installs");
        return list;
    }
    const QJsonObject root = doc.object();
    for (auto it = root.begin(); it != root.end(); ++it) {
        const QJsonObject o = it.value().toObject();
        Installed g;
        g.appName      = o.value("app_name").toString(it.key());
        g.title        = o.value("title").toString();
        g.installPath  = nativePath(o.value("install_path").toString());
        g.executable   = o.value("executable").toString();
        g.version      = o.value("version").toString();
        g.installSize  = static_cast<qint64>(o.value("install_size").toDouble());
        g.isDlc        = o.value("is_dlc").toBool();
        g.needsVerification = o.value("needs_verification").toBool();
        g.prereqInfo   = o.value("prereq_info").toObject();
        list << g;
    }
    return list;
}

QJsonObject readGameMetadata(const QString &appName) {
    QFile file(configDir() + "/metadata/" + appName + ".json");
    if (!file.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}

std::vector<EpicGame> installedGames() {
    std::vector<EpicGame> games;
    for (const Installed &g : readInstalled()) {
        if (g.isDlc) continue;
        EpicGame e;
        e.appName      = s(g.appName);
        e.displayName  = epic_clean_title(s(g.title.isEmpty() ? g.appName : g.title));
        e.installDir   = fs::path(g.installPath.toStdWString());
        e.launchExe    = s(g.executable);
        e.installSize  = g.installSize;
        e.viaLegendary = true;
        const QJsonObject meta = readGameMetadata(g.appName).value("metadata").toObject();
        e.catalogNamespace = s(meta.value("namespace").toString());
        e.catalogItemId    = s(meta.value("id").toString());
        std::error_code ec;
        if (!fs::is_directory(e.installDir, ec)) {
            vlog::item("EpicScan", e.displayName, vlog::Status::Skipped,
                       "Legendary lists it at " + s(g.installPath) +
                       " but the folder is gone (drive unplugged, or deleted by hand)");
            continue;
        }
        games.push_back(std::move(e));
    }
    return games;
}

bool hasStoredSession() {
    QFile file(configDir() + "/user.json");
    if (!file.open(QIODevice::ReadOnly)) return false;
    const QJsonObject o = QJsonDocument::fromJson(file.readAll()).object();
    return !o.isEmpty() && o.contains("refresh_token");
}

QString extractAuthCode(const QString &text) {
    static const QRegularExpression keyed(
        "\"authorizationCode\"\\s*:\\s*\"([0-9a-fA-F]{32})\"");
    static const QRegularExpression bare("^\"?([0-9a-fA-F]{32})\"?$");
    QRegularExpressionMatch m = keyed.match(text);
    if (m.hasMatch()) return m.captured(1).toLower();
    m = bare.match(text.trimmed());
    if (m.hasMatch()) return m.captured(1).toLower();
    return {};
}

ClipboardCodeWatcher::ClipboardCodeWatcher(QObject *parent) : QObject(parent) {}

void ClipboardCodeWatcher::setActive(bool on) {
    QClipboard *clipboard = QGuiApplication::clipboard();
    if (!on) {
        if (m_connection) {
            disconnect(m_connection);
            m_connection = {};
            vlog::line("EpicAuth", "clipboard watch off");
        }
        return;
    }
    if (m_connection || !clipboard) return;
    vlog::line("EpicAuth", "clipboard watch on: copying Epic's code page signs in by itself "
                           "(only a code is acted on; nothing else is read into the log)");
    m_connection = connect(clipboard, &QClipboard::dataChanged, this, [this, clipboard]() {
        const QString text = clipboard->text();
        const QString code = extractAuthCode(text);
        if (code.isEmpty()) return;   // something else was copied
        vlog::add_secret(s(code));
        vlog::line("EpicAuth", "picked an authorization code up from the clipboard -- signing "
                               "in and clearing it from the clipboard");
        disconnect(m_connection);
        m_connection = {};
        // A moment later rather than at once: the clipboard is still busy
        // from being read here, and anything the player copies in that
        // moment is theirs to keep. The code is spent well before then.
        QTimer::singleShot(1500, this, [clipboard, text]() {
            if (clipboard->text() == text) {
                clipboard->clear();
                vlog::line("EpicAuth", "authorization code cleared from the clipboard");
            } else {
                vlog::line("EpicAuth", "clipboard holds something newer -- left as it is");
            }
        });
        emit codeFound(code);
    });
}

bool signInSucceeded(const Result &r) {
    const QString err = QString::fromUtf8(r.err);
    return r.ok && !err.contains("Login attempt failed") && !err.contains("Log in failed") &&
           !err.contains("Logging in failed") && hasStoredSession();
}

QString resumeFilePath(const QString &appName) {
    return nativePath(configDir() + "/tmp/" + appName + ".resume");
}

bool parseProgressLine(const QString &line, Progress &p) {
    static const QRegularExpression progressRe(
        "= Progress: ([\\d.]+)% \\(\\d+/\\d+\\), Running for [\\d:]+, "
        "ETA: (\\d+):(\\d+):(\\d+)");
    static const QRegularExpression downloadedRe(
        "- Downloaded: ([\\d.]+) MiB, Written: ([\\d.]+) MiB");
    static const QRegularExpression rateRe("\\+ Download\\s+- ([\\d.]+) MiB/s \\(raw\\)");
    static const QRegularExpression installSizeRe("Install size: ([\\d.]+) MiB");
    static const QRegularExpression downloadSizeRe("Download size: ([\\d.]+) MiB");

    QRegularExpressionMatch m = progressRe.match(line);
    if (m.hasMatch()) {
        p.percent = m.captured(1).toDouble();
        p.etaSeconds = m.captured(2).toLongLong() * 3600 + m.captured(3).toLongLong() * 60 +
                       m.captured(4).toLongLong();
        return true;
    }
    if ((m = downloadedRe.match(line)).hasMatch()) {
        p.downloadedMiB = m.captured(1).toDouble();
        p.writtenMiB    = m.captured(2).toDouble();
        return true;
    }
    if ((m = rateRe.match(line)).hasMatch()) {
        p.rawMiBps = m.captured(1).toDouble();
        return true;
    }
    if ((m = installSizeRe.match(line)).hasMatch()) {
        p.installSizeMiB = m.captured(1).toDouble();
        return true;
    }
    if ((m = downloadSizeRe.match(line)).hasMatch()) {
        p.downloadSizeMiB = m.captured(1).toDouble();
        return true;
    }
    return false;
}

// ── Job ─────────────────────────────────────────────────────────────────────

QString Job::kindName(Kind kind) {
    switch (kind) {
        case Kind::Install: return QStringLiteral("install");
        case Kind::Update:  return QStringLiteral("update");
        case Kind::Import:  return QStringLiteral("import");
        case Kind::Repair:  return QStringLiteral("repair");
    }
    return QStringLiteral("job");
}

Job::Job(Kind kind, QString appName, QString title, QStringList args, QObject *parent)
    : QObject(parent), m_kind(kind), m_appName(std::move(appName)),
      m_title(std::move(title)), m_args(std::move(args)) {}

Job::~Job() {
#ifdef _WIN32
    // KILL_ON_JOB_CLOSE: closing the handle ends every process in the job,
    // which is what makes quitting Vortex pause a download rather than leave
    // it running unseen.
    if (m_process && m_process->state() != QProcess::NotRunning) {
        vlog::line("EpicInstall", s(m_title) + ": Vortex is closing mid-" + s(kindName(m_kind)) +
                                  " -- stopping it; it resumes from Legendary's resume file "
                                  "next time");
        m_process->disconnect(this);
    }
    if (m_jobHandle) CloseHandle(static_cast<HANDLE>(m_jobHandle));
#endif
    if (m_process) {
        m_process->waitForFinished(2000);
        delete m_process;
    }
}

qint64 Job::pid() const { return m_process ? m_process->processId() : 0; }

bool Job::start() {
    const std::string tag = s(m_title) + " (" + s(m_appName) + ")";
    if (!available()) {
        vlog::item("EpicInstall", tag, vlog::Status::Fail,
                   "legendary.exe not found at " + s(exePath()));
        return false;
    }
    QDir().mkpath(configDir());
    QDir().mkpath(rawLogDir());
    m_logFile = nativePath(rawLogDir() + "/" + m_appName + "-" +
                           QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss") + ".log");
    pruneRawLogs();
    writeRaw(QStringLiteral("# Vortex %1 of %2 (%3)\n# legendary %4\n\n")
                 .arg(kindName(m_kind), m_title, m_appName, printable(m_args))
                 .toUtf8());

    m_process = new QProcess();
    m_process->setProgram(exePath());
    m_process->setArguments(m_args);
    m_process->setProcessEnvironment(environment());
    m_process->setWorkingDirectory(configDir());
#ifdef _WIN32
    m_process->setCreateProcessArgumentsModifier(noWindowSuspended);
#endif
    connect(m_process, &QProcess::readyReadStandardOutput, this,
            [this]() { onOutput(QProcess::StandardOutput); });
    connect(m_process, &QProcess::readyReadStandardError, this,
            [this]() { onOutput(QProcess::StandardError); });
    connect(m_process, &QProcess::finished, this, &Job::onFinished);

    vlog::line("EpicInstall", tag + ": " + s(kindName(m_kind)) + " -- legendary " +
                              s(printable(m_args)));
    m_clock.start();
    m_process->start();
    if (!m_process->waitForStarted(10000)) {
        vlog::item("EpicInstall", tag, vlog::Status::Fail,
                   "could not start legendary.exe: " + s(m_process->errorString()));
        return false;
    }
    m_process->closeWriteChannel();

#ifdef _WIN32
    // Into the job before it has run a single instruction, so every worker
    // the downloader starts is in it too.
    const DWORD pidValue = static_cast<DWORD>(m_process->processId());
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    std::string jobNote;
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
        info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info, sizeof(info));
        HANDLE proc = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, pidValue);
        if (proc && AssignProcessToJobObject(job, proc)) {
            m_jobHandle = job;
            jobNote = "in a kill-on-close job object";
        } else {
            jobNote = "NOT in a job object (error " + std::to_string(GetLastError()) +
                      ") -- a pause stops only the main process";
            CloseHandle(job);
        }
        if (proc) CloseHandle(proc);
    } else {
        jobNote = "no job object (error " + std::to_string(GetLastError()) + ")";
    }
    const int resumed = resumeProcess(pidValue);
    vlog::line("EpicInstall", tag + ": pid " + std::to_string(pidValue) + ", " + jobNote +
                              ", " + std::to_string(resumed) + " thread(s) resumed; raw log " +
                              s(m_logFile));
#endif
    return true;
}

void Job::stop(const QString &why) {
    if (!m_process || m_process->state() == QProcess::NotRunning) return;
    m_stopping = true;
    m_stopWhy = why;
    vlog::line("EpicInstall", s(m_title) + ": stopping the " + s(kindName(m_kind)) + " (" +
                              s(why) + ") at " +
                              (m_progress.percent >= 0
                                   ? QString::number(m_progress.percent, 'f', 1).toStdString() + "%"
                                   : std::string("startup")));
#ifdef _WIN32
    if (m_jobHandle && TerminateJobObject(static_cast<HANDLE>(m_jobHandle), 1))
        return;
#endif
    m_process->kill();
}

void Job::writeRaw(const QByteArray &bytes) {
    QFile file(m_logFile);
    if (file.open(QIODevice::Append))
        file.write(QByteArray::fromStdString(vlog::redact_text(bytes.toStdString())));
}

void Job::onOutput(QProcess::ProcessChannel channel) {
    const int idx = channel == QProcess::StandardOutput ? 0 : 1;
    m_process->setReadChannel(channel);
    const QByteArray bytes = m_process->readAll();
    writeRaw(bytes);
    m_partial[idx] += bytes;
    int nl;
    while ((nl = m_partial[idx].indexOf('\n')) >= 0) {
        const QString line = QString::fromUtf8(m_partial[idx].left(nl)).trimmed();
        m_partial[idx].remove(0, nl + 1);
        if (line.isEmpty()) continue;
        m_lastLine = line;
        static const QRegularExpression exceptionRe("^[A-Za-z_.]*(Error|Exception): .+");
        if (exceptionRe.match(line).hasMatch())
            m_exceptionLine = line;
        if (line.contains("ERROR") || line.contains("CRITICAL") || line.contains("FATAL"))
            m_errorLines << line;
        if (line.contains("Finished installation") || line.contains("Game has been imported") ||
            line.contains("Download size is 0"))
            m_doneLine = line;
        // The few lines that say what a run is about, into vortex.log as
        // well; the rest stays in the raw file.
        if (line.contains("Install size:") || line.contains("Download size:") ||
            line.contains("Reusable size:") || line.contains("prerequisites") ||
            line.contains("Install path") || line.contains("Finished installation") ||
            line.contains("Game has been imported") || line.contains("resume"))
            vlog::line("EpicInstall", s(m_title) + ": " + s(line));
        if (parseProgressLine(line, m_progress))
            emit progressed(m_appName);
    }
}

void Job::onFinished(int exitCode, QProcess::ExitStatus status) {
    const qint64 ms = m_clock.elapsed();
    const bool ok = !m_stopping && status == QProcess::NormalExit && exitCode == 0;
    QString message;
    if (m_stopping)
        message = m_stopWhy;
    else if (ok)
        message = m_doneLine.isEmpty() ? m_lastLine : m_doneLine;
    else
        message = !m_exceptionLine.isEmpty() ? m_exceptionLine
                  : !m_errorLines.isEmpty() ? m_errorLines.last()
                  : !m_lastLine.isEmpty() ? m_lastLine
                                          : QStringLiteral("exit code %1").arg(exitCode);
    writeRaw(QStringLiteral("\n# exit %1 (%2) after %3 s\n")
                 .arg(exitCode)
                 .arg(status == QProcess::NormalExit ? "normal" : "crashed/killed")
                 .arg(ms / 1000)
                 .toUtf8());
    const std::string tag = s(m_title) + " (" + s(m_appName) + ")";
    vlog::item("EpicInstall", tag,
               ok ? vlog::Status::Ok : m_stopping ? vlog::Status::Skipped : vlog::Status::Fail,
               s(kindName(m_kind)) + (ok ? " finished" : m_stopping ? " stopped" : " failed") +
                   " after " + vlog::duration(ms / 1000) + ", exit " + std::to_string(exitCode) +
                   " -- " + s(message) + " (raw log " + s(m_logFile) + ")");
#ifdef _WIN32
    if (m_jobHandle) {
        CloseHandle(static_cast<HANDLE>(m_jobHandle));
        m_jobHandle = nullptr;
    }
#endif
    emit finished(m_appName, ok, m_stopping, message);
}

} // namespace legendary
