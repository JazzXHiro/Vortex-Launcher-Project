#include "update_manager.h"

#include "update_key.h"
#include "vortex_log.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTemporaryFile>
#include <QThread>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

using namespace Qt::StringLiterals;

namespace {

constexpr qint64 kReleaseLimit = 4 * 1024 * 1024;
constexpr qint64 kManifestLimit = 64 * 1024;
constexpr int    kCheckTimeoutMs = 20000;
constexpr int    kRecheckMs = 6 * 60 * 60 * 1000;
// After an automatic check that got nowhere: a PC just woken is often offline.
constexpr int    kRecheckSoonMs = 15 * 60 * 1000;
// Kept free beyond what the files need.
constexpr qint64 kSpareBytes = 200LL * 1024 * 1024;
// Coming down this much since the connection last dropped counts as recovered.
constexpr qint64 kRecoveredBytes = 1024 * 1024;

constexpr auto kPendingFile = "pending.json"_L1;
constexpr auto kManifestFile = "update.json"_L1;
constexpr auto kSignatureFile = "update.json.sig"_L1;
constexpr auto kJobFile = "job.txt"_L1;
constexpr auto kResultFile = "result.txt"_L1;
constexpr auto kUpdaterExe = "VortexUpdater.exe"_L1;

enum Outcome { Good, Damaged, Missing, NotRenamed };

void log(const QString &message) { vlog::line("Update", message.toStdString()); }

QByteArray readAll(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// Byte for byte: update.json's signature is over exactly what came down.
bool writeAll(const QString &path, const QByteArray &bytes) {
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}

QByteArray sha256Of(const QString &path, bool *opened) {
    QFile file(path);
    *opened = file.open(QIODevice::ReadOnly);
    if (!*opened)
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file))
        return {};
    return hash.result().toHex();
}

QString sizeText(qint64 bytes) {
    return QLocale::c().formattedDataSize(bytes, 1, QLocale::DataSizeSIFormat);
}

// VortexUpdater.exe's "name=value" lines.
QHash<QString, QString> readFields(const QString &path) {
    QHash<QString, QString> fields;
    const QStringList lines = QString::fromUtf8(readAll(path)).split(u'\n');
    for (const QString &line : lines) {
        const qsizetype eq = line.indexOf(u'=');
        if (eq > 0)
            fields.insert(line.left(eq).trimmed(), line.mid(eq + 1).trimmed());
    }
    return fields;
}

}  // namespace

UpdateManager::Config UpdateManager::launcherConfig() {
    Config config;
    config.currentVersion = QCoreApplication::applicationVersion();
    config.appDir = QCoreApplication::applicationDirPath();
    config.folder = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
                    + "/VortexLauncher/Updates"_L1;
    config.feed = QUrl(u"https://api.github.com/repos/JazzXHiro/Vortex-Launcher-Project/releases/latest"_s);
    config.publicKey = VORTEX_UPDATE_PUBLIC_KEY;
#ifdef VORTEX_TEST_NAME
    // Never the real folder, whatever is or is not set.
    config.folder = qEnvironmentVariable(
        "VORTEX_UPDATE_DIR", QDir::tempPath() + "/" VORTEX_TEST_NAME "-updates"_L1);
    config.feed = QUrl(qEnvironmentVariable("VORTEX_UPDATE_FEED"));
    config.publicKey = qgetenv("VORTEX_UPDATE_KEY");
    config.allowHttp = true;
#endif
    return config;
}

UpdateManager::UpdateManager(Config config, QObject *parent)
    : QObject(parent), m_config(std::move(config)) {
    if (!m_config.freeBytes)
        m_config.freeBytes = [](const QString &path) {
            return QStorageInfo(path).bytesAvailable();
        };

    const QDir app(m_config.appDir);
    if (!m_config.allowUninstalled
        && (!app.exists(u"unins000.exe"_s) || !app.exists(kUpdaterExe))) {
        m_unsupported = u"This copy of Vortex was not put here by the installer, so it cannot "
                        "update itself."_s;
    } else if (m_config.publicKey.isEmpty()) {
        m_unsupported = u"This build of Vortex cannot check updates, so it does not install them."_s;
    } else {
        // Installed for everyone, under Program Files, or somewhere locked down.
        QTemporaryFile probe(app.filePath(u"update-check-XXXXXX.tmp"_s));
        if (!probe.open())
            m_unsupported = u"Vortex is not allowed to change its own folder here. Download the "
                            "new version from GitHub instead."_s;
    }

    m_recheck.setSingleShot(true);
    connect(&m_recheck, &QTimer::timeout, this, [this]() { beginCheck(false); });
    m_retryTimer.setSingleShot(true);
    connect(&m_retryTimer, &QTimer::timeout, this, [this]() { request(); });
}

UpdateManager::~UpdateManager() {
    ++m_generation;
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
    }
}

QString UpdateManager::path(const QString &name) const {
    return m_config.folder + u'/' + name;
}

double UpdateManager::progress() const {
    return m_package.size > 0
               ? qBound(0.0, double(m_received) / double(m_package.size), 1.0) : 0.0;
}

void UpdateManager::setPhase(const QString &phase) {
    m_phase = phase;
    emit changed();
    emit progressChanged();
}

void UpdateManager::fail(const QString &why) {
    log("failed: "_L1 + why);
    m_reconnecting = false;
    m_error = why;
    m_exit = Exit::Nothing;
    setPhase(u"failed"_s);
}

void UpdateManager::setAutoCheck(bool on) {
    if (on == m_config.autoCheck)
        return;
    m_config.autoCheck = on;
    if (m_config.saveAutoCheck)
        m_config.saveAutoCheck(on);
    log(on ? u"automatic checks on"_s : u"automatic checks off"_s);
    emit autoCheckChanged();
    if (!on)
        m_recheck.stop();
    else if (m_started)
        beginCheck(false);
}

// ─────────────────────────────────────────────────────────────────────────────
// Checking
// ─────────────────────────────────────────────────────────────────────────────

void UpdateManager::start() {
    if (m_started || !supported())
        return;
    m_started = true;
    readPending();
    if (m_phase == "failed"_L1)
        return;   // how the last one went comes first
    if (m_config.autoCheck)
        beginCheck(false);
    else
        restoreReady();
}

void UpdateManager::beginCheck(bool manual) {
    if (!supported())
        return;
    // One already under way answers for this one too; a download, or an update
    // waiting to go in, is not dropped for a newer one. That is found on the
    // next start.
    if (m_phase == "checking"_L1) {
        m_manual = m_manual || manual;
        return;
    }
    if (m_phase != "idle"_L1 && m_phase != "available"_L1 && !(manual && m_phase == "failed"_L1)) {
        if (!manual && m_config.autoCheck)
            m_recheck.start(kRecheckMs);
        return;
    }
    m_manual = manual;
    m_recheck.stop();
    m_error.clear();
    m_checkResult.clear();
    m_checkFailed = false;
    setPhase(u"checking"_s);
    fetch(m_config.feed, kReleaseLimit, [this](const QByteArray &body) { onRelease(body); });
}

// One small file, whole. Anything that goes wrong ends the check.
void UpdateManager::fetch(const QUrl &url, qint64 limit, std::function<void(QByteArray)> then) {
    if (!m_network)
        m_network = new QNetworkAccessManager(this);
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, u"VortexLauncher"_s);
    request.setRawHeader("Accept", "application/vnd.github+json, application/octet-stream");
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    request.setTransferTimeout(kCheckTimeoutMs);
    QNetworkReply *reply = m_network->get(request);
    m_reply = reply;
    connect(reply, &QNetworkReply::downloadProgress, this, [reply, limit](qint64 got, qint64) {
        if (got > limit)
            reply->abort();
    });
    // The transfer timeout starts over with every byte; this one does not.
    QTimer::singleShot(kCheckTimeoutMs * 2, reply, &QNetworkReply::abort);
    connect(reply, &QNetworkReply::finished, this, [this, reply, then = std::move(then)]() {
        reply->deleteLater();
        m_reply = nullptr;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() == QNetworkReply::NoError && status == 200) {
            then(reply->readAll());
            return;
        }
        log("check failed: "_L1 + reply->errorString() + " (HTTP "_L1 + QString::number(status)
            + u')');
        if (status == 403 || status == 429)
            endCheck(u"GitHub is not taking any more checks from here for now. Try again in an hour."_s, true);
        else if (status == 404)
            endCheck(u"There is no release to update to right now."_s, true);
        else if (status >= 400)
            endCheck(u"GitHub is having trouble. Try again later."_s, true);
        else
            endCheck(u"Could not reach GitHub. Check your internet connection."_s, true);
    });
}

void UpdateManager::onRelease(const QByteArray &body) {
    const auto release = parseUpdateRelease(body, m_config.allowHttp);
    if (!release) {
        log(u"GitHub's answer was not a release Vortex can read"_s);
        endCheck(u"GitHub sent an answer Vortex could not read. Try again later."_s, true);
        return;
    }
    if (!updateIsNewer(release->version, m_config.currentVersion)) {
        endCheck(u"Vortex is up to date."_s, false);
        return;
    }
    const QUrl manifest = release->assets.value(kManifestFile);
    const QUrl signature = release->assets.value(kSignatureFile);
    if (manifest.isEmpty() || signature.isEmpty()) {
        // Published a moment ago and still uploading, or never meant for this.
        log(release->version + " is out without its update files"_L1);
        endCheck("Vortex "_L1 + release->version
                     + " is out, but it is not ready to install from here yet."_L1, false);
        return;
    }
    fetch(manifest, kManifestLimit, [this, release = *release, signature](const QByteArray &json) {
        m_nextJson = json;
        fetch(signature, kManifestLimit, [this, release](const QByteArray &sig) {
            onManifest(release, m_nextJson, sig);
        });
    });
}

void UpdateManager::onManifest(const UpdateRelease &release, const QByteArray &json,
                               const QByteArray &sig) {
    if (!verifyUpdateSignature(json, sig, m_config.publicKey)) {
        log(release.version + ": update.json's signature does not match -- refused"_L1);
        endCheck(u"The update could not be confirmed as genuine, so it was not offered."_s, true);
        return;
    }
    const auto manifest = parseUpdateManifest(json);
    // The signed file decides the version, and has to be the one this release
    // claims: an old one put up under a new tag is not an update.
    if (!manifest || !updateIsNewer(manifest->version, m_config.currentVersion)
        || parseUpdateVersion(manifest->version) != parseUpdateVersion(release.version)) {
        log(release.version + ": update.json does not describe this release -- refused"_L1);
        endCheck(u"The new release was put together wrongly, so it was not offered."_s, true);
        return;
    }
    const UpdatePackage *package =
        chooseUpdatePackage(*manifest, QString::fromLatin1(readAll(m_config.appDir + "/runtime.id"_L1)).trimmed());
    if (!package || !release.assets.contains(package->file)) {
        log(release.version + ": its installer is missing"_L1);
        endCheck("Vortex "_L1 + manifest->version
                     + " is out, but it is not ready to install from here yet."_L1, false);
        return;
    }
    m_package = *package;
    m_url = release.assets.value(package->file);
    m_manifestJson = json;
    m_manifestSig = sig;
    offer(*manifest, release.notes);
}

void UpdateManager::offer(const UpdateManifest &manifest, const QString &notes) {
    m_version = manifest.version;
    m_notes = notes;
    m_received = 0;
    m_announce = m_version != m_config.skippedVersion && m_version != m_ignored
                 && m_version != m_blocked;
    log(m_version + " is available ("_L1 + m_package.kind + ", "_L1 + sizeText(m_package.size)
        + (m_announce ? u")"_s : u"), ignored by the user"_s));
    m_phase = u"available"_s;
    endCheck("Vortex "_L1 + m_version + " is available."_L1, false);
}

void UpdateManager::endCheck(const QString &result, bool failed) {
    m_checkResult = result;
    m_checkFailed = failed;
    const bool found = m_phase == "available"_L1;
    // Nothing new, or no answer: one downloaded before still stands.
    if (!found) {
        if (!failed) {
            m_version.clear();
            m_announce = false;
        }
        m_phase = u"idle"_s;
    }
    if (m_config.autoCheck)
        m_recheck.start(failed ? kRecheckSoonMs : kRecheckMs);
    // An automatic check that failed says nothing.
    if (failed && !m_manual) {
        m_checkResult.clear();
        m_checkFailed = false;
    }
    const bool download = m_downloadAfterCheck;
    m_downloadAfterCheck = false;
    if (download && failed) {
        fail(result);
        return;
    }
    setPhase(m_phase);
    if (download && found)
        beginDownload();
    else
        restoreReady();
}

void UpdateManager::ignore(bool never) {
    if (m_phase != "available"_L1)
        return;
    m_ignored = m_version;
    m_announce = false;
    if (never) {
        m_config.skippedVersion = m_version;
        if (m_config.saveSkipped)
            m_config.saveSkipped(m_version);
    }
    log(m_version + (never ? " ignored for good"_L1 : " ignored until the next start"_L1));
    emit changed();
}

// ─────────────────────────────────────────────────────────────────────────────
// Downloading
// ─────────────────────────────────────────────────────────────────────────────

// Named after what it should hash to, so a part file is only ever carried on
// with the very same installer.
QString UpdateManager::partPath() const {
    return path("download-"_L1 + QString::fromLatin1(m_package.sha256.left(16)) + ".part"_L1);
}

QString UpdateManager::setupPath() const {
    return path("Vortex-"_L1 + m_version + u'-' + m_package.kind + ".exe"_L1);
}

// Room for the rest of the download, and for the files it unpacks to. The old
// files are replaced one by one, so this asks for more than it will use.
QString UpdateManager::roomProblem(qint64 have) const {
    const qint64 download = m_package.size - have + kSpareBytes;
    const qint64 unpacked = m_package.installedSize + kSpareBytes;
    const bool same = QStorageInfo(m_config.folder).rootPath()
                      == QStorageInfo(m_config.appDir).rootPath();
    const auto problem = [this](const QString &where, qint64 needed) -> QString {
        const qint64 free = m_config.freeBytes(where);
        if (free < 0 || free >= needed)
            return {};
        return "There is not enough room on drive "_L1 + QStorageInfo(where).rootPath().left(2)
               + ". Free up "_L1 + sizeText(needed - free) + " and try again."_L1;
    };
    if (same)
        return problem(m_config.folder, download + unpacked);
    const QString first = problem(m_config.folder, download);
    return first.isEmpty() ? problem(m_config.appDir, unpacked) : first;
}

void UpdateManager::install() {
    if (m_phase != "available"_L1)
        return;
    m_redownloaded = false;
    beginDownload();
}

void UpdateManager::beginDownload() {
    m_error.clear();
    m_retries = 0;
    m_receivedAtRetry = 0;
    m_reconnecting = false;
    if (!QDir().mkpath(m_config.folder)) {
        fail(u"Vortex could not make a folder for the download."_s);
        return;
    }
    if (QFileInfo(setupPath()).size() == m_package.size) {
        m_received = m_package.size;
        verify();
        return;
    }
    clearFolder({ QFileInfo(partPath()).fileName() });
    const qint64 have = QFileInfo(partPath()).size();
    m_received = have > m_package.size ? 0 : have;
    if (const QString problem = roomProblem(m_received); !problem.isEmpty()) {
        fail(problem);
        return;
    }
    log("downloading "_L1 + m_package.file + (m_received > 0
            ? ", carrying on from "_L1 + sizeText(m_received) : QString()));
    setPhase(u"downloading"_s);
    request();
}

void UpdateManager::request() {
    if (m_phase != "downloading"_L1)
        return;
    m_part.close();
    m_part.setFileName(partPath());
    if (!m_part.open(QIODevice::ReadWrite)) {
        fail(u"Vortex could not save the download: "_s + m_part.errorString());
        return;
    }
    if (m_part.size() > m_package.size)
        m_part.resize(0);
    m_received = m_part.size();
    m_part.seek(m_received);
    if (m_received == m_package.size) {
        m_part.close();
        verify();
        return;
    }

    if (!m_network)
        m_network = new QNetworkAccessManager(this);
    QNetworkRequest request(m_url);
    request.setHeader(QNetworkRequest::UserAgentHeader, u"VortexLauncher"_s);
    // As the bytes are, or the count and the range would be of something else.
    request.setRawHeader("Accept-Encoding", "identity");
    if (m_received > 0)
        request.setRawHeader("Range", "bytes=" + QByteArray::number(m_received) + '-');
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    request.setTransferTimeout(m_config.stallTimeoutMs);
    m_headersSeen = false;
    m_acceptBody = false;
    m_reply = m_network->get(request);
    connect(m_reply, &QNetworkReply::readyRead, this, &UpdateManager::onData);
    connect(m_reply, &QNetworkReply::finished, this, &UpdateManager::onFinished);
}

void UpdateManager::onHeaders() {
    m_headersSeen = true;
    const int status = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status == 206) {
        const QByteArray range = m_reply->rawHeader("Content-Range");
        m_acceptBody = range.startsWith("bytes " + QByteArray::number(m_received) + '-');
        if (m_acceptBody)
            return;
    }
    if (status == 200) {
        // The whole of it, asked for or not.
        m_part.resize(0);
        m_part.seek(0);
        m_received = 0;
        m_acceptBody = true;
    }
}

void UpdateManager::onData() {
    if (!m_reply)
        return;
    if (!m_headersSeen)
        onHeaders();
    const QByteArray data = m_reply->readAll();
    if (!m_acceptBody || data.isEmpty())
        return;
    if (m_received + data.size() > m_package.size) {
        QNetworkReply *reply = m_reply;
        m_reply = nullptr;
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
        m_part.close();
        QFile::remove(partPath());
        fail(u"The download is not the file it should be. Try again."_s);
        return;
    }
    if (m_part.write(data) != data.size() || !m_part.flush()) {
        const bool full = m_config.freeBytes(m_config.folder) < data.size() + 1024 * 1024;
        const QString why = m_part.errorString();
        QNetworkReply *reply = m_reply;
        m_reply = nullptr;
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
        m_part.close();
        fail(full ? u"The drive filled up during the download. Free some space and try again."_s
                  : "Vortex could not save the download: "_L1 + why);
        return;
    }
    m_received += data.size();
    if (m_reconnecting) {
        m_reconnecting = false;
        emit changed();
    }
    // Coming down again: the next drop gets its full share of tries.
    if (m_received - m_receivedAtRetry > kRecoveredBytes)
        m_retries = 0;
    // A few times a second is all the bar can show.
    if (!m_sinceProgress.isValid() || m_sinceProgress.elapsed() >= 60
        || m_received == m_package.size) {
        m_sinceProgress.start();
        emit progressChanged();
    }
}

void UpdateManager::onFinished() {
    if (!m_reply)
        return;
    onData();
    if (!m_reply)
        return;   // that failed
    QNetworkReply *reply = m_reply;
    m_reply = nullptr;
    reply->deleteLater();
    m_part.close();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();

    if (m_received == m_package.size) {
        verify();
        return;
    }
    if (status == 404 || status == 410) {
        fail(u"This release changed while it was downloading. Try again."_s);
        return;
    }
    if (status == 416 || (status == 206 && !m_acceptBody)) {
        // What is on disk does not fit the file on offer.
        QFile::remove(partPath());
        m_received = 0;
    }
    log("download interrupted at "_L1 + sizeText(m_received) + ": "_L1 + reply->errorString()
        + " (HTTP "_L1 + QString::number(status) + u')');
    connectionLost();
}

void UpdateManager::connectionLost() {
    if (m_retries >= m_config.maxRetries) {
        fail(m_received > 0
                 ? u"The connection was lost. Try again carries on from where it stopped."_s
                 : u"The download could not be started. Check your internet connection."_s);
        return;
    }
    // 2, 4, 8, 16, 32 seconds.
    const int delay = m_config.retryDelayMs << m_retries;
    ++m_retries;
    m_receivedAtRetry = m_received;
    m_reconnecting = true;
    emit changed();
    emit progressChanged();
    m_retryTimer.start(delay);
}

void UpdateManager::cancel() {
    if (m_phase != "downloading"_L1 && m_phase != "verifying"_L1)
        return;
    log(u"download cancelled"_s);
    ++m_generation;
    m_retryTimer.stop();
    if (m_reply) {
        QNetworkReply *reply = m_reply;
        m_reply = nullptr;
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
    m_part.close();
    QFile::remove(partPath());
    m_received = 0;
    m_reconnecting = false;
    // Still there in Settings, but the notice does not come straight back.
    m_ignored = m_version;
    m_announce = false;
    setPhase(u"available"_s);
}

// Off the UI thread: a couple of hundred MB to read back.
void UpdateManager::verify() {
    setPhase(m_restoring ? u"checking"_s : u"verifying"_s);
    const int generation = ++m_generation;
    const QString part = partPath();
    const QString setup = setupPath();
    const QByteArray wanted = m_package.sha256;
    auto outcome = std::make_shared<int>(Missing);
    QThread *thread = QThread::create([part, setup, wanted, outcome]() {
        const bool done = !QFile::exists(part);
        bool opened = false;
        const QByteArray hash = sha256Of(done ? setup : part, &opened);
        if (!opened)
            *outcome = Missing;
        else if (hash != wanted)
            *outcome = Damaged;
        else if (done)
            *outcome = Good;
        else {
            QFile::remove(setup);
            // An antivirus likes to hold a new exe for a moment.
            *outcome = NotRenamed;
            for (int i = 0; i < 25 && *outcome != Good; ++i) {
                if (QFile::rename(part, setup))
                    *outcome = Good;
                else
                    QThread::msleep(200);
            }
        }
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    connect(thread, &QThread::finished, this, [this, generation, outcome]() {
        if (generation == m_generation
            && (m_phase == "verifying"_L1 || (m_restoring && m_phase == "checking"_L1)))
            onVerified(*outcome);
    });
    thread->start();
}

void UpdateManager::onVerified(int outcome) {
    if (outcome == Good) {
        m_restoring = false;
        if (!writeAll(path(kManifestFile), m_manifestJson)
            || !writeAll(path(kSignatureFile), m_manifestSig))
            log(u"could not keep update.json -- it is fetched again next time"_s);
        savePending(u"ready"_s);
        log(m_version + " is downloaded and checked"_L1);
        setPhase(u"ready"_s);
        return;
    }
    if (m_restoring) {
        // Nobody asked for this one just now, so nobody is told: it is offered
        // from the start again.
        m_restoring = false;
        log(m_version + ": the earlier download is no longer good -- dropped"_L1);
        clearFolder();
        m_received = 0;
        if (m_url.isEmpty())
            m_version.clear();
        setPhase(m_url.isEmpty() ? u"idle"_s : u"available"_s);
        return;
    }
    if (outcome == Damaged) {
        QFile::remove(partPath());
        QFile::remove(setupPath());
        m_received = 0;
        if (!m_redownloaded) {
            log(u"the download does not match its checksum -- once more"_s);
            m_redownloaded = true;
            beginDownload();
            return;
        }
        fail(u"The download came through damaged twice, so it was not used. Try again later."_s);
        return;
    }
    fail(outcome == Missing
             ? u"The download disappeared before it could be used. Your antivirus may have removed it."_s
             : u"The download is in use by another program. Try again in a moment."_s);
}

void UpdateManager::retry() {
    if (m_phase != "failed"_L1)
        return;
    m_redownloaded = false;
    m_ignored.clear();
    m_blocked.clear();
    // Already down, and it was the installing that failed: no need of GitHub.
    m_error.clear();
    m_phase = u"idle"_s;
    m_restored = false;
    restoreReady();
    if (m_restoring)
        return;
    // Asked for afresh, in case the release is what changed; the part file is
    // named by its hash, so the same one carries on.
    m_downloadAfterCheck = true;
    beginCheck(true);
}

void UpdateManager::dismiss() {
    m_updatedTo.clear();
    m_updatedNotes.clear();
    if (m_phase == "failed"_L1) {
        m_error.clear();
        m_announce = false;
        m_ignored = m_version;
        m_phase = m_url.isEmpty() ? u"idle"_s : u"available"_s;
        if (m_config.autoCheck && !m_recheck.isActive())
            m_recheck.start(kRecheckMs);
    }
    setPhase(m_phase);
}

// ─────────────────────────────────────────────────────────────────────────────
// Installing
// ─────────────────────────────────────────────────────────────────────────────

void UpdateManager::later() {
    if (m_phase != "ready"_L1)
        return;
    m_exit = Exit::Later;
    log(m_version + " goes in when Vortex closes"_L1);
    emit changed();
}

// Changed their mind about one that is waiting: gone, and offered in Settings.
void UpdateManager::discard() {
    if (m_phase != "ready"_L1)
        return;
    log(m_version + " will not be installed"_L1);
    m_exit = Exit::Nothing;
    clearFolder();
    m_received = 0;
    m_ignored = m_version;
    m_announce = false;
    if (m_url.isEmpty()) {
        m_version.clear();
        setPhase(u"idle"_s);
    } else {
        setPhase(u"available"_s);
    }
}

void UpdateManager::restartNow() {
    if (m_phase != "ready"_L1)
        return;
    // Found out now, while there is still a window to say so in.
    if (QFileInfo(setupPath()).size() != m_package.size) {
        fail(u"The download disappeared before it could be used. Your antivirus may have removed it."_s);
        return;
    }
    const QString exe = path(kUpdaterExe);
    QFile::remove(exe);
    if (!QFile::copy(m_config.appDir + u'/' + kUpdaterExe, exe) && !QFile::exists(exe)) {
        fail(u"Vortex could not get its updater ready. Try again."_s);
        return;
    }
    m_exit = Exit::Restart;
    setPhase(u"closing"_s);
    log("closing to install "_L1 + m_version);
    emit quitRequested();
}

bool UpdateManager::shouldInstall() const {
    if (m_exit == Exit::Nothing)
        return false;
    bool ending = m_sessionEnding.isValid() && m_sessionEnding.elapsed() < 60000;
#ifdef _WIN32
    ending = ending || GetSystemMetrics(SM_SHUTTINGDOWN);
#endif
    if (ending)
        log(m_version + " waits: Windows is shutting down"_L1);
    return !ending && QFileInfo(setupPath()).size() == m_package.size;
}

bool UpdateManager::startUpdater(bool runInTray) {
    const QString exe = path(kUpdaterExe);
    QFile::remove(exe);
    if (!QFile::copy(m_config.appDir + u'/' + kUpdaterExe, exe) && !QFile::exists(exe)) {
        log(u"could not copy VortexUpdater.exe -- the update waits for the next start"_s);
        return false;
    }
    const auto native = [](const QString &p) { return QDir::toNativeSeparators(p).toUtf8(); };
    QByteArray job;
    job += "version=" + m_version.toUtf8() + '\n';
    job += "setup=" + native(setupPath()) + '\n';
    job += "sha256=" + m_package.sha256 + '\n';
    job += "app=" + native(QDir(m_config.appDir).absolutePath()) + '\n';
    job += QByteArray("relaunch=") + (m_exit == Exit::Restart ? "1" : "0") + '\n';
    job += QByteArray("tray=") + (runInTray ? "1" : "0") + '\n';
    job += "pid=" + QByteArray::number(QCoreApplication::applicationPid()) + '\n';
    QFile::remove(path(kResultFile));
    if (!writeAll(path(kJobFile), job)) {
        log(u"could not write the updater's job -- the update waits for the next start"_s);
        return false;
    }
    savePending(u"installing"_s);
    // Its own folder as the working directory: the app's would be held open.
    if (QProcess::startDetached(exe, {}, m_config.folder)) {
        log("handing over to VortexUpdater.exe for "_L1 + m_version);
        return true;
    }
    log(u"could not start VortexUpdater.exe -- the update waits for the next start"_s);
    savePending(u"ready"_s);
    return false;
}

// ─────────────────────────────────────────────────────────────────────────────
// Across starts
// ─────────────────────────────────────────────────────────────────────────────

void UpdateManager::savePending(const QString &phase) const {
    QJsonObject object;
    object["phase"_L1] = phase;
    object["from"_L1] = m_config.currentVersion;
    object["to"_L1] = m_version;
    object["notes"_L1] = m_notes;
    if (!writeAll(path(kPendingFile), QJsonDocument(object).toJson()))
        log(u"could not save the update's state"_s);
}

// Everything of ours but what is named. Never the folder's strangers, and an
// exe still running simply stays until next time.
void UpdateManager::clearFolder(const QStringList &keep) const {
    const QStringList ours = QDir(m_config.folder).entryList(
        { u"download-*.part"_s, u"Vortex-*.exe"_s, u"pending.json"_s, u"update.json"_s,
          u"update.json.sig"_s, u"job.txt"_s, u"result.txt"_s, u"VortexUpdater.exe"_s,
          u"*.tmp"_s },
        QDir::Files);
    for (const QString &name : ours)
        if (!keep.contains(name))
            QFile::remove(path(name));
}

void UpdateManager::readPending() {
    const QJsonObject pending = QJsonDocument::fromJson(readAll(path(kPendingFile))).object();
    const QString to = pending.value("to"_L1).toString();
    const QString phase = pending.value("phase"_L1).toString();
    if (parseUpdateVersion(to).isNull())
        return;

    if (!updateIsNewer(to, m_config.currentVersion)) {
        // This is that version, or the user has put a newer one in by hand.
        if (phase == "installing"_L1
            && parseUpdateVersion(to) == parseUpdateVersion(m_config.currentVersion)) {
            m_updatedTo = to;
            m_updatedNotes = pending.value("notes"_L1).toString();
            log("updated from "_L1 + pending.value("from"_L1).toString() + " to "_L1 + to);
        }
        clearFolder();
        emit changed();
        return;
    }
    if (phase != "installing"_L1)
        return;   // downloaded and waiting: restoreReady()

    const QHash<QString, QString> result = readFields(path(kResultFile));
    m_version = to;
    m_notes = pending.value("notes"_L1).toString();
    savePending(u"ready"_s);
    if (result.value(u"ok"_s) == "1"_L1) {
        // Setup finished, and this is still the old version: the release holds
        // another one than it says. Offering it again would go round for ever.
        m_blocked = to;
        m_config.skippedVersion = to;
        if (m_config.saveSkipped)
            m_config.saveSkipped(to);
        clearFolder();
        fail("Vortex "_L1 + to + " was installed, but this is still "_L1 + m_config.currentVersion
             + ". It will not be offered again by itself."_L1);
        return;
    }
    const QString why = result.value(u"why"_s);
    fail(why.isEmpty() ? u"The update was interrupted before it finished."_s : why);
}

// One downloaded on an earlier start and never installed. Checked again from
// the signature up, as if it had just come down.
void UpdateManager::restoreReady() {
    if (m_restored || (m_phase != "idle"_L1 && m_phase != "available"_L1))
        return;
    m_restored = true;
    const QByteArray json = readAll(path(kManifestFile));
    const QByteArray sig = readAll(path(kSignatureFile));
    const QJsonObject pending = QJsonDocument::fromJson(readAll(path(kPendingFile))).object();
    if (json.isEmpty() || pending.isEmpty())
        return;
    const auto manifest = parseUpdateManifest(json);
    if (!manifest || !verifyUpdateSignature(json, sig, m_config.publicKey)
        || !updateIsNewer(manifest->version, m_config.currentVersion)) {
        clearFolder();
        return;
    }
    // Something newer still has come out since: that is what is offered.
    if (m_phase == "available"_L1 && manifest->version != m_version)
        return;
    const UpdatePackage *package = chooseUpdatePackage(
        *manifest, QString::fromLatin1(readAll(m_config.appDir + "/runtime.id"_L1)).trimmed());
    if (!package)
        return;
    const QString offered = m_version;
    const UpdatePackage offeredPackage = m_package;
    m_version = manifest->version;
    m_package = *package;
    if (QFileInfo(setupPath()).size() != m_package.size) {
        if (m_phase == "available"_L1) {
            m_version = offered;
            m_package = offeredPackage;
        } else {
            m_version.clear();
        }
        return;
    }
    if (m_notes.isEmpty())
        m_notes = pending.value("notes"_L1).toString();
    m_manifestJson = json;
    m_manifestSig = sig;
    m_received = m_package.size;
    log(m_version + " was downloaded earlier -- checking it"_L1);
    m_restoring = true;
    verify();
}
