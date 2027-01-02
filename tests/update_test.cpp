// Updates to Vortex itself: what is offered, what is believed and how a
// download copes (ui/update_feed.cpp, ui/update_manager.cpp).
// Build with -DVORTEX_BUILD_TESTS=ON, run VortexUpdateTest.exe.
//
// Releases come from a server in here that can be told to fail each way a real
// one does. Nothing leaves the PC, and no installer is run.

#include "update_manager.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>

#include <cstdio>

using namespace Qt::StringLiterals;

static int g_failed = 0;
static int g_checks = 0;

static void check(bool ok, const char *what) {
    ++g_checks;
    if (!ok) {
        ++g_failed;
        std::printf("FAIL  %s\n", what);
        std::fflush(stdout);
    }
}
static void same(const QString &got, const QString &wanted, const char *what) {
    check(got == wanted, what);
    if (got != wanted)
        std::printf("      got \"%s\"\n      wanted \"%s\"\n", qPrintable(got), qPrintable(wanted));
}

// ── A key of the test's own ──────────────────────────────────────────────────

struct Key {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_KEY_HANDLE handle = nullptr;
    QByteArray        publicHex;

    Key() {
        BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_ECDSA_P256_ALGORITHM, nullptr, 0);
        BCryptGenerateKeyPair(algorithm, &handle, 256, 0);
        BCryptFinalizeKeyPair(handle, 0);
        QByteArray blob(sizeof(BCRYPT_ECCKEY_BLOB) + 64, 0);
        ULONG size = 0;
        BCryptExportKey(handle, nullptr, BCRYPT_ECCPUBLIC_BLOB, reinterpret_cast<PUCHAR>(blob.data()),
                        ULONG(blob.size()), &size, 0);
        publicHex = blob.mid(sizeof(BCRYPT_ECCKEY_BLOB)).toHex();
    }
    ~Key() {
        BCryptDestroyKey(handle);
        BCryptCloseAlgorithmProvider(algorithm, 0);
    }
    QByteArray sign(const QByteArray &data) const {
        QByteArray hash = QCryptographicHash::hash(data, QCryptographicHash::Sha256);
        QByteArray sig(64, 0);
        ULONG size = 0;
        BCryptSignHash(handle, nullptr, reinterpret_cast<PUCHAR>(hash.data()), ULONG(hash.size()),
                       reinterpret_cast<PUCHAR>(sig.data()), ULONG(sig.size()), &size, 0);
        return sig.toHex();
    }
};

// ── The rules ────────────────────────────────────────────────────────────────

static void testVersions() {
    check(updateIsNewer("1.10.0", "1.9.9"), "1.10 is newer than 1.9");
    check(updateIsNewer("v1.7.0", "1.6.2"), "a v in front is no matter");
    check(updateIsNewer("2.0", "1.99.99"), "2.0 is newer than 1.99.99");
    check(!updateIsNewer("1.7.0", "1.7.0"), "the same one is not newer");
    check(!updateIsNewer("1.7", "1.7.0"), "1.7 and 1.7.0 are the same");
    check(!updateIsNewer("1.7.0", "1.7"), "and the other way round");
    check(!updateIsNewer("1.6.1", "1.6.2"), "an older one is not newer");
    for (const char *bad : { "", "v", "1", "latest", "1.7.0-beta", "1.7.0 beta", "1..7", "-1.7",
                             "1.7.0.0.0", "99999999999.1", "1.7\n2.0" })
        check(!updateIsNewer(QString::fromLatin1(bad), "1.0.0"), bad);
    check(!updateIsNewer("9.9.9", "dev"), "an unreadable version of our own offers nothing");
}

static QByteArray packageJson(const QByteArray &fields) {
    return "{\"format\":1,\"version\":\"1.7.0\",\"packages\":[{" + fields + "}]}";
}

static void testManifests() {
    const QByteArray sha(64, 'a');
    const QByteArray good = "\"kind\":\"full\",\"file\":\"VortexSetup.exe\",\"size\":10,\"sha256\":\"" + sha + "\"";
    check(parseUpdateManifest(packageJson(good)).has_value(), "a good manifest");
    const std::pair<const char *, QByteArray> bad[] = {
        { "empty", "" },
        { "cut short", packageJson(good).left(60) },
        { "a list", "[]" },
        { "another format", packageJson(good).replace("\"format\":1", "\"format\":2") },
        { "no version", packageJson(good).replace("1.7.0", "") },
        { "no packages", "{\"format\":1,\"version\":\"1.7.0\",\"packages\":[]}" },
        { "a path as a name", packageJson(good).replace("VortexSetup.exe", "..\\\\evil.exe") },
        { "not an exe", packageJson(good).replace("VortexSetup.exe", "VortexSetup.bat") },
        { "a short hash", packageJson(good).replace(sha, sha.left(63)) },
        { "no size", packageJson(good).replace("10", "0") },
        { "a negative size", packageJson(good).replace("10", "-10") },
        { "a huge size", packageJson(good).replace("10", "99999999999999999") },
        { "an app package for no runtime", packageJson(good).replace("full", "app") },
    };
    for (const auto &[what, json] : bad)
        check(!parseUpdateManifest(json).has_value(), what);

    const QByteArray both = packageJson(
        good + "},{\"kind\":\"app\",\"runtime\":\"r1\",\"file\":\"VortexUpdate.exe\",\"size\":5,\"sha256\":\""
        + sha + "\"},{\"kind\":\"delta\",\"file\":\"x\"");
    const auto manifest = parseUpdateManifest(both);
    check(manifest && manifest->packages.size() == 2, "a kind it does not know is passed over");
    if (manifest) {
        check(chooseUpdatePackage(*manifest, "r1")->kind == "app", "the small one for the same runtime");
        check(chooseUpdatePackage(*manifest, "r2")->kind == "full", "the full one for another");
        check(chooseUpdatePackage(*manifest, "")->kind == "full", "the full one when it cannot tell");
    }

    check(!parseUpdateRelease("{\"tag_name\":\"v1.7.0\",\"draft\":true}"), "a draft");
    check(!parseUpdateRelease("{\"tag_name\":\"v1.7.0\",\"prerelease\":true}"), "a pre-release");
    check(!parseUpdateRelease("<html>"), "a page instead of an answer");
    const auto release = parseUpdateRelease(
        "{\"tag_name\":\"v1.7.0\",\"assets\":[{\"name\":\"a\",\"browser_download_url\":\"http://x/a\"},"
        "{\"name\":\"b\",\"browser_download_url\":\"https://x/b\"},{\"name\":\"c\","
        "\"browser_download_url\":\"file:///c\"}]}");
    check(release && release->assets.size() == 1 && release->assets.contains("b"), "only https counts");
}

static void testSignatures(const Key &key) {
    const QByteArray data = "{\"version\":\"1.7.0\"}\n";
    const QByteArray sig = key.sign(data);
    const Key other;
    check(verifyUpdateSignature(data, sig, key.publicHex), "a good signature");
    check(verifyUpdateSignature(data, sig + "\r\n", key.publicHex), "with a line end after it");
    check(!verifyUpdateSignature(data + " ", sig, key.publicHex), "one byte more");
    check(!verifyUpdateSignature(data, sig, other.publicHex), "another key");
    check(!verifyUpdateSignature(data, "", key.publicHex), "no signature");
    check(!verifyUpdateSignature(data, sig.left(126), key.publicHex), "half a signature");
    check(!verifyUpdateSignature(data, QByteArray(128, '0'), key.publicHex), "all zeros");
    check(!verifyUpdateSignature(data, "<html>" + sig, key.publicHex), "a page round it");
    check(!verifyUpdateSignature(data, sig, ""), "no key");
}

static void testNotes() {
    same(cleanReleaseNotes("**New** <img src=x> ![p](http://x/p.png) end"),
         "**New** &lt;img src=x>  end", "no HTML and no pictures");
    check(cleanReleaseNotes(QString(100000, 'x')).size() < 21000, "very long notes are cut");
}

// ── A server that can fail ───────────────────────────────────────────────────

struct Server : QTcpServer {
    struct Release {
        QByteArray version = "1.7.0";
        QByteArray claims;             // update.json's version, when another
        QByteArray setup;
        QByteArray notes = "What is new.";
        bool       files = true;       // update.json among the assets
        bool       badSignature = false;
        bool       badHash = false;
    };
    const Key &key;
    Release    release;
    int        feedStatus = 200;
    QByteArray feedBody;               // in place of a real answer
    bool       silent = false;         // takes the request, never answers
    int        dropAfter = -1;         // installer bytes sent before the line drops
    int        drops = 0;              // how many times it does
    bool       ignoreRange = false;
    int        setupStatus = 0;        // in place of the installer
    int        damaged = 0;            // how many times it comes down altered
    int        extra = 0;              // bytes too many
    int        feedHits = 0, setupHits = 0;
    QList<QByteArray> ranges;
    int        chunk = 0;              // > 0: this many bytes every 10 ms

    explicit Server(const Key &k) : key(k) {
        release.setup = QByteArray(3 * 1024 * 1024, 0);
        for (qsizetype i = 0; i < release.setup.size(); ++i)
            release.setup[i] = char((i * 31 + i / 777) & 0xff);
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this]() {
            QTcpSocket *socket = nextPendingConnection();
            connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            connect(socket, &QTcpSocket::readyRead, this, [this, socket]() {
                QByteArray request = socket->property("in").toByteArray() + socket->readAll();
                if (!request.contains("\r\n\r\n")) {
                    socket->setProperty("in", request);
                    return;
                }
                socket->setProperty("in", QByteArray());
                answer(socket, request);
            });
        });
    }
    QByteArray base() const { return "http://127.0.0.1:" + QByteArray::number(serverPort()); }

    QByteArray manifest() const {
        QByteArray sha = QCryptographicHash::hash(release.setup, QCryptographicHash::Sha256).toHex();
        if (release.badHash)
            sha.fill('0');
        return "{\n \"format\": 1,\n \"version\": \""
               + (release.claims.isEmpty() ? release.version : release.claims)
               + "\",\n \"packages\": [{\"kind\":\"full\",\"file\":\"VortexSetup.exe\",\"size\":"
               + QByteArray::number(release.setup.size()) + ",\"sha256\":\"" + sha + "\"}]\n}\n";
    }
    void reply(QTcpSocket *socket, int status, const QByteArray &body, const QByteArray &headers = {}) {
        socket->write("HTTP/1.1 " + QByteArray::number(status) + " x\r\nConnection: close\r\nContent-Length: "
                      + QByteArray::number(body.size()) + "\r\n" + headers + "\r\n" + body);
        socket->disconnectFromHost();
    }
    void answer(QTcpSocket *socket, const QByteArray &request) {
        const QByteArray what = request.split(' ').value(1);
        if (what == "/feed") {
            ++feedHits;
            if (silent)
                return;
            QJsonArray assets;
            const auto asset = [&](const QString &name) {
                assets.append(QJsonObject{ { "name", name },
                    { "browser_download_url", QString::fromLatin1(base()) + "/" + name } });
            };
            asset("VortexSetup.exe");
            if (release.files) {
                asset("update.json");
                asset("update.json.sig");
            }
            const QJsonObject object{ { "tag_name", "v" + QString::fromLatin1(release.version) },
                { "body", QString::fromUtf8(release.notes) }, { "assets", assets } };
            reply(socket, feedStatus, feedBody.isEmpty() ? QJsonDocument(object).toJson() : feedBody);
        } else if (what == "/update.json") {
            reply(socket, 200, manifest());
        } else if (what == "/update.json.sig") {
            reply(socket, 200, release.badSignature ? key.sign("something else") : key.sign(manifest()));
        } else if (what == "/VortexSetup.exe") {
            ++setupHits;
            sendSetup(socket, request);
        } else {
            reply(socket, 404, "");
        }
    }
    void sendSetup(QTcpSocket *socket, const QByteArray &request) {
        if (setupStatus) {
            reply(socket, setupStatus, "no");
            return;
        }
        qint64 from = 0;
        const qsizetype at = request.toLower().indexOf("range: bytes=");
        QByteArray range;
        if (at >= 0) {
            range = request.mid(at + 13, request.indexOf('-', at + 13) - at - 13);
            from = range.toLongLong();
        }
        ranges.append(range);
        QByteArray body = release.setup;
        if (damaged > 0) {
            --damaged;
            body[body.size() / 2] = char(body[body.size() / 2] + 1);
        }
        body += QByteArray(extra, 'x');
        QByteArray head = "HTTP/1.1 200 OK\r\n";
        if (from > 0 && !ignoreRange) {
            if (from >= body.size()) {
                reply(socket, 416, "");
                return;
            }
            head = "HTTP/1.1 206 Partial\r\nContent-Range: bytes " + QByteArray::number(from) + "-"
                   + QByteArray::number(body.size() - 1) + "/" + QByteArray::number(body.size()) + "\r\n";
            body = body.mid(from);
        }
        head += "Connection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n";
        socket->write(head);
        if (dropAfter >= 0 && drops > 0) {
            --drops;
            socket->write(body.left(dropAfter));
            socket->flush();
            QTimer::singleShot(80, socket, [socket]() { socket->abort(); });
            return;
        }
        if (chunk > 0) {
            auto *timer = new QTimer(socket);
            auto left = std::make_shared<QByteArray>(body);
            connect(timer, &QTimer::timeout, socket, [this, socket, left, timer]() {
                socket->write(left->left(chunk));
                left->remove(0, chunk);
                if (left->isEmpty()) {
                    timer->stop();
                    socket->disconnectFromHost();
                }
            });
            timer->start(10);
            return;
        }
        socket->write(body);
        socket->disconnectFromHost();
    }
};

// ── One launcher ─────────────────────────────────────────────────────────────

struct Bench {
    const Key     &key;
    QTemporaryDir  temp;
    Server         server;
    qint64         freeBytes = 1LL << 40;
    bool           savedAuto = true;
    QString        skipped;
    QString        current = "1.6.2";
    bool           autoCheck = true;
    std::unique_ptr<UpdateManager> manager;
    int            quits = 0;

    explicit Bench(const Key &k) : key(k), server(k) {
        QDir(temp.path()).mkpath("app");
        QFile exe(temp.path() + "/app/VortexUpdater.exe");
        (void)exe.open(QIODevice::WriteOnly);
        exe.write("not really");
    }
    QString folder() const { return temp.path() + "/updates"; }
    QString file(const QString &name) const { return folder() + "/" + name; }
    QString setup(const QString &version = "1.7.0") const { return file("Vortex-" + version + "-full.exe"); }

    // As the launcher starting: a new manager on whatever the last one left.
    UpdateManager &start(bool begin = true) {
        manager.reset();
        UpdateManager::Config config;
        config.currentVersion = current;
        config.appDir = temp.path() + "/app";
        config.folder = folder();
        config.feed = QUrl(QString::fromLatin1(server.base()) + "/feed");
        config.publicKey = key.publicHex;
        config.allowHttp = true;
        config.allowUninstalled = true;
        config.stallTimeoutMs = 600;
        config.retryDelayMs = 20;
        config.maxRetries = 3;
        config.freeBytes = [this](const QString &) { return freeBytes; };
        config.autoCheck = autoCheck;
        config.skippedVersion = skipped;
        config.saveAutoCheck = [this](bool on) { savedAuto = on; autoCheck = on; };
        config.saveSkipped = [this](const QString &v) { skipped = v; };
        manager = std::make_unique<UpdateManager>(config);
        QObject::connect(manager.get(), &UpdateManager::quitRequested, [this]() { ++quits; });
        if (begin)
            manager->start();
        return *manager;
    }
    bool until(const std::function<bool()> &done, int ms = 8000) {
        QElapsedTimer clock;
        clock.start();
        while (!done() && clock.elapsed() < ms)
            QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, 20);
        return done();
    }
    bool phase(const char *wanted, int ms = 8000) {
        const bool ok = until([&]() { return manager->phase() == QLatin1String(wanted); }, ms);
        if (!ok)
            std::printf("      phase is %s (%s), wanted %s\n", qPrintable(manager->phase()),
                        qPrintable(manager->error() + manager->checkResult()), wanted);
        return ok;
    }
    void settle(int ms = 60) { until([]() { return false; }, ms); }
    QByteArray read(const QString &name) const {
        QFile f(file(name));
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }
    void write(const QString &path, const QByteArray &bytes) const {
        QFile f(path);
        if (f.open(QIODevice::WriteOnly))
            f.write(bytes);
    }
    int files(const QString &pattern) const {
        return int(QDir(folder()).entryList({ pattern }, QDir::Files).size());
    }
    bool ready() {
        start();
        if (!phase("available"))
            return false;
        manager->install();
        return phase("ready");
    }
};

static void testChecking(const Key &key) {
    {
        Bench b(key);
        auto &m = b.start();
        check(b.phase("available"), "a newer release is offered");
        same(m.version(), "1.7.0", "by its version");
        same(m.notes(), "What is new.", "with its notes");
        check(m.announce(), "and announced");
        check(b.server.setupHits == 0, "nothing is downloaded unasked");
        m.start();
        m.start();
        b.settle();
        check(b.server.feedHits == 1, "starting again does nothing");
    }
    for (const char *version : { "1.6.2", "1.6.1", "1.6" }) {
        Bench b(key);
        b.server.release.version = version;
        auto &m = b.start(false);
        m.check();
        check(b.phase("checking") && b.phase("idle"), "not a newer one");
        same(m.checkResult(), "Vortex is up to date.", "and says so");
        check(!m.checkFailed(), "without calling it a failure");
    }
    // Failures: quiet on its own, a reason when asked.
    const auto fails = [&](const char *what, const std::function<void(Server &)> &breakIt,
                           const QString &says) {
        Bench b(key);
        breakIt(b.server);
        auto &m = b.start();
        b.until([&]() { return m.phase() == "idle" && b.server.feedHits > 0; });
        check(m.phase() == "idle" && m.checkResult().isEmpty() && !m.checkFailed() && m.error().isEmpty(),
              what);
        m.check();
        b.until([&]() { return m.phase() != "checking"; });
        check(m.phase() == "idle" && m.checkFailed() && m.checkResult().contains(says), what);
        if (!m.checkResult().contains(says))
            std::printf("      says \"%s\"\n", qPrintable(m.checkResult()));
        check(b.files("*") == 0, "and leaves nothing behind");
    };
    fails("GitHub's limit", [](Server &s) { s.feedStatus = 403; }, "hour");
    fails("too many requests", [](Server &s) { s.feedStatus = 429; }, "hour");
    fails("GitHub in trouble", [](Server &s) { s.feedStatus = 503; }, "trouble");
    fails("no release at all", [](Server &s) { s.feedStatus = 404; }, "no release");
    fails("a broken answer", [](Server &s) { s.feedBody = "{\"tag_name\": \"v1."; }, "could not read");
    fails("a sign-in page of some Wi-Fi", [](Server &s) { s.feedBody = "<html>"; }, "could not read");
    fails("a wrong signature", [](Server &s) { s.release.badSignature = true; }, "genuine");
    fails("a file that names another version", [](Server &s) { s.release.claims = "1.8.0"; }, "wrongly");
    fails("an old file under a new tag", [](Server &s) { s.release.claims = "1.6.0"; }, "wrongly");
    {
        Bench b(key);
        b.server.close();
        auto &m = b.start(false);
        m.check();
        b.until([&]() { return m.phase() == "idle"; });
        check(m.checkFailed() && m.checkResult().contains("internet"), "offline");
    }
    {
        Bench b(key);
        b.server.release.files = false;
        auto &m = b.start(false);
        m.check();
        b.until([&]() { return m.phase() == "idle"; });
        check(!m.checkFailed() && m.checkResult().contains("not ready"), "a release without update files");
    }
    {
        Bench b(key);
        b.autoCheck = false;
        auto &m = b.start();
        b.settle();
        check(b.server.feedHits == 0, "switched off, it asks nobody");
        m.check();
        check(b.phase("available"), "Check now still works");
        m.setAutoCheck(true);
        check(b.savedAuto && b.phase("available") && b.server.feedHits == 2, "switched on, it checks at once");
    }
    {
        Bench b(key);
        b.server.silent = true;
        auto &m = b.start(false);
        m.check();
        m.check();
        m.check();
        b.settle();
        check(b.server.feedHits == 1 && m.phase() == "checking", "pressing Check now again changes nothing");
        b.manager.reset();
        check(true, "closing in the middle of a check");
    }
    {
        Bench b(key);
        QFile::remove(b.temp.path() + "/app/VortexUpdater.exe");
        UpdateManager::Config config;
        config.currentVersion = "1.6.2";
        config.appDir = b.temp.path() + "/app";
        config.folder = b.folder();
        config.publicKey = key.publicHex;
        UpdateManager m(config);
        m.start();
        m.check();
        check(!m.supported() && !m.unsupportedReason().isEmpty() && m.phase() == "idle",
              "a copy that was not installed leaves itself alone");
    }
}

static void testIgnoring(const Key &key) {
    Bench b(key);
    {
        auto &m = b.start();
        b.phase("available");
        m.ignore(false);
        check(!m.announce() && m.phase() == "available", "ignored: quiet, still in Settings");
        m.check();
        b.settle(20);
        b.phase("available");
        check(!m.announce(), "still quiet after another check");
    }
    {
        auto &m = b.start();
        b.phase("available");
        check(m.announce(), "asked again on the next start");
        m.ignore(true);
        same(b.skipped, "1.7.0", "for good, it is remembered");
    }
    {
        auto &m = b.start();
        b.phase("available");
        check(!m.announce(), "and stays quiet on the next start");
        m.install();
        check(b.phase("ready"), "Settings can still install it");
        m.discard();
    }
    b.server.release.version = "1.7.1";
    auto &m = b.start();
    b.phase("available");
    check(m.announce() && m.version() == "1.7.1", "a newer one is announced");
}

static void testDownloading(const Key &key) {
    {
        Bench b(key);
        check(b.ready(), "downloaded and checked");
        QFile f(b.setup());
        check(f.open(QIODevice::ReadOnly) && f.readAll() == b.server.release.setup, "byte for byte");
        check(b.files("*.part") == 0, "no part file left");
        check(b.read("update.json") == b.server.manifest(), "update.json kept as it came");
        b.manager->install();
        b.manager->install();
        b.settle();
        check(b.server.setupHits == 1, "Install pressed again does nothing");
    }
    {
        Bench b(key);
        b.server.dropAfter = 700000;
        b.server.drops = 2;
        auto &m = b.start();
        b.phase("available");
        bool said = false;
        QObject::connect(&m, &UpdateManager::changed, [&]() { said = said || m.reconnecting(); });
        m.install();
        check(b.phase("ready"), "carries on after two drops");
        check(said, "and said it was trying again");
        check(b.server.ranges.size() == 3 && b.server.ranges[1] == "700000" && b.server.ranges[2] == "1400000",
              "from where it stopped");
    }
    {
        Bench b(key);
        b.server.dropAfter = 100;
        b.server.drops = 99;
        auto &m = b.start();
        b.phase("available");
        m.install();
        check(b.phase("failed"), "gives up in the end");
        check(m.error().contains("carries on") && b.files("*.part") == 1, "keeping what it has");
        check(b.server.setupHits == 4, "after the tries it is allowed");
        b.server.drops = 0;
        m.retry();
        check(b.phase("ready") && b.server.ranges.last() == "400", "Try again carries on");
    }
    {
        Bench b(key);
        b.server.dropAfter = 500000;
        b.server.drops = 1;
        b.server.ignoreRange = true;
        b.start();
        b.phase("available");
        b.manager->install();
        check(b.phase("ready"), "a server that will not resume starts over");
    }
    {
        Bench b(key);
        b.server.chunk = 20000;
        auto &m = b.start();
        b.phase("available");
        m.install();
        b.until([&]() { return m.received() > 200000; });
        check(m.progress() > 0 && m.progress() < 1, "progress while it comes in");
        m.cancel();
        check(m.phase() == "available" && !m.announce() && b.files("*") == 0, "cancelled: nothing kept");
        m.cancel();
        b.settle();
        check(m.phase() == "available", "cancelled twice");
        b.server.chunk = 0;
        m.install();
        check(b.phase("ready"), "and started again");
    }
    {
        Bench b(key);
        b.server.chunk = 20000;
        b.start();
        b.phase("available");
        b.manager->install();
        b.until([&]() { return b.manager->received() > 200000; });
        b.manager.reset();
        check(b.files("*.part") == 1, "closed in the middle: the part is kept");
        b.server.chunk = 0;
        b.start();
        check(b.phase("available"), "offered again on the next start");
        b.manager->install();
        check(b.phase("ready") && b.server.ranges.last().toLongLong() > 200000, "and carried on");
    }
    {
        Bench b(key);
        b.server.chunk = 20000;
        b.start();
        b.phase("available");
        b.manager->install();
        b.until([&]() { return b.manager->received() > 200000; });
        b.manager.reset();
        b.server.chunk = 0;
        b.server.release.setup += "a newer build under the same tag";
        b.start();
        b.phase("available");
        b.manager->install();
        check(b.phase("ready") && b.server.ranges.last().isEmpty(), "a replaced release starts from nothing");
        check(b.files("*.part") == 0, "without the old part");
    }
    {
        Bench b(key);
        b.freeBytes = 1000;
        b.start();
        b.phase("available");
        b.manager->install();
        check(b.phase("failed") && b.manager->error().contains("room") && b.server.setupHits == 0,
              "no room: says so before it starts");
        b.freeBytes = 1LL << 40;
        b.manager->retry();
        check(b.phase("ready"), "room made: Try again works");
    }
    {
        Bench b(key);
        b.start();
        b.phase("available");
        b.write(b.folder(), "a file where the folder goes");
        b.manager->install();
        check(b.phase("failed") && !b.manager->error().isEmpty(), "a folder that cannot be made");
    }
    {
        Bench b(key);
        b.start();
        b.phase("available");
        b.server.setupStatus = 404;
        b.manager->install();
        check(b.phase("failed") && b.manager->error().contains("changed"), "a release taken down midway");
        b.manager->dismiss();
        check(b.manager->phase() == "available" && !b.manager->announce(), "closed: back to Settings only");
    }
    {
        Bench b(key);
        b.start();
        b.phase("available");
        b.server.setupStatus = 503;
        b.manager->install();
        check(b.phase("failed") && b.server.setupHits == 4, "a server in trouble is tried again");
    }
}

static void testVerifying(const Key &key) {
    {
        Bench b(key);
        b.server.damaged = 1;
        check(b.ready() && b.server.setupHits == 2, "damaged once: fetched again by itself");
    }
    {
        Bench b(key);
        b.server.release.badHash = true;
        b.start();
        b.phase("available");
        b.manager->install();
        check(b.phase("failed") && b.manager->error().contains("damaged"), "never the right file: not used");
        check(b.files("*.exe") == 0 && b.files("*.part") == 0, "and not kept");
        check(!b.manager->shouldInstall(), "and not installed");
    }
    {
        Bench b(key);
        b.server.extra = 5000;
        b.start();
        b.phase("available");
        b.manager->install();
        check(b.phase("failed") && b.files("*.exe") == 0, "longer than it should be");
    }
    {
        Bench b(key);
        check(b.ready(), "ready, and then");
        QFile::remove(b.setup());
        b.manager->restartNow();
        check(b.manager->phase() == "failed" && b.manager->error().contains("antivirus") && b.quits == 0,
              "gone before it is used: says so, stays open");
        b.manager->retry();
        check(b.phase("ready"), "Try again fetches it");
    }
}

static void testLater(const Key &key) {
    {
        Bench b(key);
        b.ready();
        auto &m = *b.manager;
        check(!m.shouldInstall(), "ready but not chosen: closing installs nothing");
        m.later();
        check(m.installsOnClose() && m.shouldInstall() && !m.restarting(), "Later installs on close");
        m.setSessionEnding();
        check(!m.shouldInstall(), "but not while Windows shuts down");
        // The next start, still the old version.
        const int before = b.server.setupHits;
        auto &n = b.start();
        check(b.phase("ready") && b.server.setupHits == before, "offered again, no second download");
        check(!n.installsOnClose() && !n.shouldInstall(), "and asked about again");
        n.discard();
        check(n.phase() == "available" && b.files("*") == 0, "Don't install throws it away");
    }
    {
        Bench b(key);
        b.ready();
        b.manager->later();
        b.server.release.version = "1.7.1";
        b.start();
        check(b.phase("available") && b.manager->version() == "1.7.1", "a newer one takes its place");
        b.manager->install();
        check(b.phase("ready") && !QFile::exists(b.setup()) && QFile::exists(b.setup("1.7.1")),
              "and the old installer goes");
    }
    {
        Bench b(key);
        b.ready();
        b.manager->later();
        QByteArray bytes = b.server.release.setup;
        bytes[1000] = char(bytes[1000] + 1);
        b.write(b.setup(), bytes);
        b.start();
        check(b.phase("available"), "altered since: offered from the start again");
        b.settle(150);
        check(b.manager->phase() == "available" && !QFile::exists(b.setup()), "and thrown away");
    }
    {
        Bench b(key);
        b.ready();
        b.server.close();
        auto &m = b.start();
        check(b.phase("ready") && m.version() == "1.7.0" && m.notes() == "What is new.",
              "offline on the next start: still ready");
        QByteArray json = b.read("update.json");
        b.write(b.file("update.json"), json.replace("1.7.0", "1.9.0"));
        b.start();
        b.until([&]() { return b.manager->phase() == "idle" && !QFile::exists(b.setup()); });
        check(b.manager->phase() == "idle" && !QFile::exists(b.setup()), "its description altered: refused");
    }
    {
        Bench b(key);
        b.autoCheck = false;
        b.start(false);
        b.manager->check();
        b.phase("available");
        b.manager->install();
        b.phase("ready");
        const int hits = b.server.feedHits;
        b.start();
        check(b.phase("ready") && b.server.feedHits == hits, "checks off: still ready, asking nobody");
    }
}

static void testInstalling(const Key &key) {
    // No updater is started here: what one leaves is written by hand.
    const auto handedOver = [](Bench &b, const QByteArray &result) {
        b.ready();
        b.manager->restartNow();
        check(b.quits == 1 && b.manager->phase() == "closing" && b.manager->restarting()
                  && b.manager->shouldInstall(), "Restart now closes the launcher");
        b.manager->restartNow();
        check(b.quits == 1, "once");
        check(QFile::exists(b.file("VortexUpdater.exe")), "with the updater copied out");
        QByteArray pending = b.read("pending.json");
        b.write(b.file("pending.json"), pending.replace("\"ready\"", "\"installing\""));
        if (!result.isEmpty())
            b.write(b.file("result.txt"), result);
    };
    {
        Bench b(key);
        handedOver(b, "ok=1\nexit=0\nwhy=\n");
        b.current = "1.7.0";
        auto &m = b.start();
        same(m.updatedTo(), "1.7.0", "in: says so");
        same(m.updatedNotes(), "What is new.", "with the notes");
        check(b.phase("idle") && b.files("*") == 0, "and cleans up");
        m.dismiss();
        check(m.updatedTo().isEmpty(), "until dismissed");
        b.start();
        check(b.manager->updatedTo().isEmpty(), "and only once");
    }
    {
        Bench b(key);
        handedOver(b, "ok=0\r\nexit=5\r\nwhy=A Vortex file is in use.\r\n");
        auto &m = b.start();
        check(m.phase() == "failed", "not in: says so");
        same(m.error(), "A Vortex file is in use.", "with the updater's reason");
        const int hits = b.server.setupHits;
        m.retry();
        check(b.phase("ready") && b.server.setupHits == hits, "Try again uses what is there");
        m.restartNow();
        check(b.quits == 2, "and goes again");
    }
    {
        Bench b(key);
        handedOver(b, "");
        check(b.start().phase() == "failed" && b.manager->error().contains("interrupted"), "killed midway");
        b.manager->dismiss();
        b.start();
        check(b.phase("ready"), "offered on the start after");
    }
    {
        Bench b(key);
        handedOver(b, "ok=1\n");
        auto &m = b.start();
        check(m.phase() == "failed" && m.error().contains("1.6.2"), "in, but still the old version");
        m.dismiss();
        b.start();
        b.phase("available");
        check(!b.manager->announce() && b.files("*.exe") == 0, "not offered round and round");
    }
    {
        Bench b(key);
        handedOver(b, "ok=1\n");
        b.current = "1.8.0";
        auto &m = b.start();
        b.phase("idle");
        check(m.updatedTo().isEmpty() && b.files("*") == 0, "a newer one put in by hand: nothing to say");
    }
    for (const char *junk : { "", "{", "[1,2]", "{\"to\":5}", "{\"to\":\"1.7.0\",\"phase\":\"?\"}" }) {
        Bench b(key);
        QDir().mkpath(b.folder());
        b.write(b.file("pending.json"), junk);
        b.start();
        check(b.phase("available"), "a broken state file");
    }
    {
        Bench b(key);
        QDir().mkpath(b.folder());
        b.write(b.file("someone-elses.txt"), "keep");
        b.ready();
        b.manager->discard();
        check(QFile::exists(b.file("someone-elses.txt")), "files that are not its own are left alone");
    }
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const Key key;
    const QString only = app.arguments().value(1);
    const std::pair<const char *, std::function<void()>> parts[] = {
        { "rules", [&]() { testVersions(); testManifests(); testSignatures(key); testNotes(); } },
        { "checking", [&]() { testChecking(key); testIgnoring(key); } },
        { "downloading", [&]() { testDownloading(key); testVerifying(key); } },
        { "installing", [&]() { testLater(key); testInstalling(key); } },
    };
    for (const auto &[name, run] : parts)
        if (only.isEmpty() || only == QLatin1String(name)) {
            std::printf("%s\n", name);
            std::fflush(stdout);
            run();
        }
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
