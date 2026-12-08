// Tests for the Epic sign-in paths in ui/legendary_runner.cpp, run against
// the real legendary.exe next to the build:
//
//   1. extractAuthCode()        -- what counts as a code in copied text
//   2. ClipboardCodeWatcher     -- real clipboard changes from another process
//   3. a rejected code          -- `auth --code` failing, and the code never
//                                  reaching vortex.log
//
// Everything Legendary writes goes to a throwaway %APPDATA% (so the real
// %APPDATA%\VortexLauncher\legendary session is never touched), deleted at
// the end. Built only with -DVORTEX_BUILD_TESTS=ON; run from the build folder:
//   VortexEpicTest.exe
// Exit code: the number of failed checks.

#include "legendary_runner.h"
#include "vortex_log.h"

#include <QClipboard>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <cstdio>

namespace {

int g_failed = 0;
int g_passed = 0;

void check(bool ok, const char *what, const QString &detail = {}) {
    (ok ? g_passed : g_failed)++;
    std::printf("  %s  %s%s%s\n", ok ? "PASS" : "FAIL", what,
                detail.isEmpty() ? "" : "  -- ", detail.toUtf8().constData());
    vlog::line("EpicTest", std::string(ok ? "PASS " : "FAIL ") + what);
}

void section(const char *name) {
    std::printf("\n== %s\n", name);
    vlog::line("EpicTest", std::string("== ") + name);
}

// Sets the clipboard from another process, as a browser's copy would.
void externalCopy(const QString &text) {
    QFile f(QDir::temp().filePath("vortex_epic_test_clip.txt"));
    f.open(QIODevice::WriteOnly);
    f.write(text.toUtf8());
    f.close();
    QProcess::execute("powershell", { "-NoProfile", "-Command",
                                      "Get-Content -Raw -Encoding UTF8 '" + f.fileName() +
                                          "' | Set-Clipboard" });
    f.remove();
}

// Pumps events for up to ms, or until done() is true.
void pump(int ms, const std::function<bool()> &done = {}) {
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        if (done && done()) return;
        QThread::msleep(20);
    }
}

const QString kFake = QStringLiteral("0123456789abcdef0123456789abcdef");

// Epic's redirect page as Brave copies it with Ctrl+A, Ctrl+C.
QString bravePage(const QString &code) {
    return "Pretty-print \n{\n  \"warning\": \"Do not share this code with any 3rd party "
           "service. It allows full access to your Epic account.\",\n  \"redirectUrl\": "
           "\"https://localhost/launcher/authorized?code=" + code + "\",\n  "
           "\"authorizationCode\": \"" + code + "\",\n  \"exchangeCode\": null,\n  "
           "\"sid\": null\n}\n";
}

} // namespace

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);

    // Legendary's state goes to a throwaway %APPDATA% for the whole run.
    QTemporaryDir appData;
    qputenv("APPDATA", QDir::toNativeSeparators(appData.path()).toUtf8());
    vlog::phase("Epic sign-in tests");
    std::printf("legendary: %s\nconfig:    %s\n", legendary::exePath().toUtf8().constData(),
                legendary::configDir().toUtf8().constData());

    // ── 1 ──────────────────────────────────────────────────────────────────
    section("1. extractAuthCode");
    check(legendary::extractAuthCode(kFake) == kFake, "bare code");
    check(legendary::extractAuthCode("  \"" + kFake + "\"\n") == kFake, "quoted code, whitespace");
    check(legendary::extractAuthCode(kFake.toUpper()) == kFake, "upper-case code, lower-cased");
    check(legendary::extractAuthCode(bravePage(kFake)) == kFake, "Brave page with Pretty-print");
    check(legendary::extractAuthCode("{\"authorizationCode\":\"" + kFake + "\"}") == kFake,
          "compact JSON");
    check(legendary::extractAuthCode(bravePage(kFake).replace(
              "\"authorizationCode\": \"" + kFake + "\"", "\"authorizationCode\": null")).isEmpty(),
          "page with authorizationCode null -> none");
    check(legendary::extractAuthCode(kFake.left(31)).isEmpty(), "31 characters -> none");
    check(legendary::extractAuthCode(kFake + "0").isEmpty(), "33 characters -> none");
    check(legendary::extractAuthCode("hello world").isEmpty(), "ordinary text -> none");
    check(legendary::extractAuthCode("see " + kFake + " here").isEmpty(),
          "code inside a sentence -> none");
    check(legendary::extractAuthCode("zz23456789abcdef0123456789abcdef").isEmpty(),
          "not hex -> none");

    // ── 2 ──────────────────────────────────────────────────────────────────
    section("2. ClipboardCodeWatcher (clipboard set from another process)");
    QClipboard *cb = QGuiApplication::clipboard();
    const QString before = cb->text();
    {
        // A code already on the clipboard before the watch starts is stale.
        externalCopy(bravePage(kFake));
        pump(500);
        legendary::ClipboardCodeWatcher watcher;
        QString found;
        int fired = 0;
        QObject::connect(&watcher, &legendary::ClipboardCodeWatcher::codeFound,
                         [&](const QString &c) { found = c; ++fired; });
        watcher.setActive(true);
        pump(1500);
        check(fired == 0, "stale code already on the clipboard is ignored");

        externalCopy("some unrelated text the player copied");
        pump(2000);
        check(fired == 0 && watcher.isActive(), "unrelated text ignored, still watching");

        externalCopy(bravePage(kFake));
        pump(4000, [&]() { return fired > 0; });
        check(fired == 1 && found == kFake, "copied Brave page -> code picked up",
              found.isEmpty() ? "nothing found" : QString());
        check(!watcher.isActive(), "watch switched itself off");
        pump(2500);
        check(cb->text().isEmpty(), "clipboard cleared of the code");

        externalCopy(bravePage(kFake));
        pump(1500);
        check(fired == 1, "no second pick-up once off");
    }
    {
        // Something else copied between the pick-up and its clear: the
        // newer content stays. The newer copy is made from codeFound, which
        // runs before the clear the watcher queued.
        legendary::ClipboardCodeWatcher watcher;
        int fired = 0;
        QObject::connect(&watcher, &legendary::ClipboardCodeWatcher::codeFound,
                         [&](const QString &) {
                             ++fired;
                             QTimer::singleShot(200, [cb]() { cb->setText("newer text"); });
                         });
        watcher.setActive(true);
        externalCopy("\"" + kFake + "\"");   // a bare, quoted code
        pump(4000, [&]() { return fired > 0; });
        pump(2500);
        check(fired == 1, "copied bare code picked up");
        check(cb->text() == "newer text", "newer clipboard content left alone",
              "clipboard now: \"" + cb->text().left(40) + "\"");
        watcher.setActive(true);
        watcher.setActive(false);
        check(!watcher.isActive(), "setActive(false) stops the watch");
    }
    cb->setText(before);

    // ── 3 ──────────────────────────────────────────────────────────────────
    section("3. a rejected code");
    const legendary::Result bad =
        legendary::run({ "auth", "--code", kFake }, 90000, "test: fake code", { kFake });
    check(!legendary::signInSucceeded(bad), "a made-up code is not a sign-in",
          QStringLiteral("exit %1: %2").arg(bad.exitCode).arg(bad.errorLine()));
    check(bad.errorLine().contains("Login attempt failed"),
          "the error line says why", bad.errorLine());
    check(!legendary::hasStoredSession(), "no session stored after the refusal");
    {
        QFile log(QString::fromStdString(vlog::file_path()));
        log.open(QIODevice::ReadOnly);
        const QByteArray text = log.readAll();
        check(!text.contains(kFake.toUtf8()), "the code never appears in vortex.log");
        check(text.contains("auth --code ***"), "the logged command line shows ***");
    }

    std::printf("\n%d passed, %d failed\n", g_passed, g_failed);
    vlog::line("EpicTest", std::to_string(g_passed) + " passed, " + std::to_string(g_failed) +
                               " failed; throwaway config removed");
    return g_failed;
}
