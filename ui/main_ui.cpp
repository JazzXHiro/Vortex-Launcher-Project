#include "background_trim.h"
#include "cover_http_cache.h"
#include "cover_thumb_provider.h"
#include "instance_names.h"
#include "steam_client_internal.h"
#include "update_manager.h"
#include "vortex_bridge.h"
#include "vortex_log.h"
#include <QCoreApplication>
#include <QDir>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QProcess>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSessionManager>
#include <QtWebEngineQuick/qtwebenginequickglobal.h>
#include <QtWebView/qtwebviewfunctions.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

using namespace Qt::StringLiterals;

// Defined in ui/controller_support.cpp — publishes the gamepad to QML as the
// "controller" context property. A no-op when no XInput pad is present.
void installControllerSupport(QQmlApplicationEngine &engine);

#ifdef _WIN32
// True when Vortex's files are being replaced right now, by VortexUpdater.exe
// or by Setup run by hand: a launcher that carried on would run half old and
// half new, and hold files open that Setup has yet to replace.
static bool updateInProgress() {
  const auto held = [](const wchar_t *name) {
    HANDLE mutex = OpenMutexW(SYNCHRONIZE, FALSE, name);
    if (mutex)
      CloseHandle(mutex);
    return mutex != nullptr;
  };
  // Setup's own "Launch Vortex" starts this a moment before Setup is gone.
  for (int i = 0; i < 25 && !held(VORTEX_UPDATER_MUTEX) && held(VORTEX_SETUP_MUTEX); ++i)
    Sleep(200);
  if (!held(VORTEX_UPDATER_MUTEX) && !held(VORTEX_SETUP_MUTEX))
    return false;
  if (const HWND updater = FindWindowW(VORTEX_UPDATER_CLASS, nullptr)) {
    if (IsIconic(updater))
      ShowWindow(updater, SW_RESTORE);
    SetForegroundWindow(updater);
  } else {
    MessageBoxW(nullptr, L"Vortex is being updated. Open it again in a minute.", L"Vortex",
                MB_OK | MB_ICONINFORMATION | MB_SETFOREGROUND);
  }
  return true;
}
#endif

int main(int argc, char *argv[]) {
#ifdef _WIN32
  if (updateInProgress())
    return 0;
#endif

  // Has to come before the application object (SteamLogin.qml). Cheap:
  // Chromium itself starts only when the first WebEngineView is created.
  QtWebEngineQuick::initialize();

  // YouTube trailers play in Qt WebView on Edge's WebView2, which has the
  // H.264/AAC that Qt WebEngine lacks and so gets HD (YouTubePlayer.qml). Qt
  // WebView would otherwise pick its WebEngine backend. WebView2 also holds
  // back unmuted autoplay until the user clicks into the page, where the
  // trailer is meant to start on the click that opened it. Both are left alone
  // when already set, so either can be overridden from outside.
  if (!qEnvironmentVariableIsSet("QT_WEBVIEW_PLUGIN"))
    qputenv("QT_WEBVIEW_PLUGIN", "webview2");
  if (!qEnvironmentVariableIsSet("WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS"))
    qputenv("WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS", "--autoplay-policy=no-user-gesture-required");
  QtWebView::initialize();

  QGuiApplication app(argc, argv);

#ifdef _WIN32
  // Tells VortexTray.exe the launcher is up: it hands what it is timing to
  // LibraryWatch and exits. Held for the life of the process, so a crash
  // releases it too.
  HANDLE launcherMutex = CreateMutexW(nullptr, FALSE, VORTEX_LAUNCHER_MUTEX);
#endif

  // VORTEX_VERSION comes from project() in CMakeLists.txt. QML reads it back as
  // Qt.application.version (SettingsWindow.qml).
  QCoreApplication::setApplicationVersion(QStringLiteral(VORTEX_VERSION));

  // In a build tree the exe sits at out/build/<config>/VortexLauncher.exe while
  // the data files (local_game_dirs.txt, preferences.json, Images/, …) sit at
  // the project root three levels up; in a deployed build they sit beside the
  // exe. CMakeLists.txt in the presumed root is what tells the two apart.
  {
    QDir appDir(QCoreApplication::applicationDirPath());
    QDir devDir = appDir;
    devDir.cdUp(); // <config> → build
    devDir.cdUp(); // build    → out
    devDir.cdUp(); // out      → project root

    if (QFile::exists(devDir.absolutePath() + "/CMakeLists.txt")) {
        QDir::setCurrent(devDir.absolutePath());
    } else {
        QDir::setCurrent(appDir.absolutePath());
    }
  }

  // Open the log now that the working directory is settled, so the session
  // header is the first thing in the file and every fetch the scan performs
  // lands in it. Also switches stdout to unbuffered, which is what makes the
  // console usable as a live view.
  vlog::init();
  if (!vlog::file_path().empty())
    vlog::line("Vortex", "Logging to " + vlog::file_path());

  // The interface font, embedded so it looks the same on every PC. One variable
  // file holds every weight. Segoe UI covers what it lacks, and stands in for
  // it if it cannot be loaded.
  {
    QStringList families{u"Segoe UI"_s};
    const int id = QFontDatabase::addApplicationFont(
        u":/Vortex/third_party/schibsted-grotesk/SchibstedGrotesk.ttf"_s);
    const QStringList loaded = QFontDatabase::applicationFontFamilies(id);
    if (!loaded.isEmpty())
      families.prepend(loaded.constFirst());
    else
      vlog::line("Vortex", "[warn] The interface font did not load; using Segoe UI");
    QFont font = QGuiApplication::font();
    font.setFamilies(families);
    QGuiApplication::setFont(font);
  }

  // The "Basic" style, so the custom Button backgrounds and contentItems in
  // GameDetails.qml work without warnings.
  QQuickStyle::setStyle("Basic");

  // Declared before the engine so it is destroyed after it. The other way
  // round, vortexApi turns null while the QML tree is still alive and every
  // binding on it throws during shutdown.
  VortexBridge bridge;
  // Before the engine for the same reason: QML has it as `updates`.
  UpdateManager::Config updateConfig = UpdateManager::launcherConfig();
  updateConfig.autoCheck = bridge.checkForUpdates();
  updateConfig.skippedVersion = bridge.skippedUpdate();
  updateConfig.saveAutoCheck = [&bridge](bool on) { bridge.setCheckForUpdates(on); };
  updateConfig.saveSkipped = [&bridge](const QString &version) { bridge.setSkippedUpdate(version); };
  UpdateManager updates(std::move(updateConfig));
  QObject::connect(&updates, &UpdateManager::quitRequested, &app, [&bridge]() {
    bridge.setRestartingForUpdate(true);
    QCoreApplication::exit(0);
  }, Qt::QueuedConnection);
  QObject::connect(&app, &QGuiApplication::commitDataRequest, &updates,
                   [&updates](QSessionManager &) { updates.setSessionEnding(); },
                   Qt::DirectConnection);
  // Also before the engine: it hands the factory to its loader threads and
  // must not find it gone while it shuts them down.
  CoverHttpCacheFactory coverCache;
  // Before the engine for the same reason as the bridge: QML binds to it.
  // See background_trim.h.
  BackgroundTrim backgroundTrim(&bridge);

  QQmlApplicationEngine engine;
  engine.rootContext()->setContextProperty("vortexApi", &bridge);
  engine.rootContext()->setContextProperty("backgroundTrim", &backgroundTrim);
  engine.rootContext()->setContextProperty("updates", &updates);
  // Remote covers off disk rather than the CDN once fetched. See
  // cover_http_cache.h. Before load(), so the first image already uses it.
  engine.setNetworkAccessManagerFactory(&coverCache);
  // Grid covers, pre-scaled and kept on disk. See cover_thumb_provider.h.
  // The engine owns the provider; QML also reaches it as coverThumbs to
  // prewarm the library's covers after a scan.
  auto *coverThumbs = new CoverThumbProvider;
  engine.addImageProvider(u"coverthumb"_s, coverThumbs);
  engine.rootContext()->setContextProperty("coverThumbs", coverThumbs);

  // Must happen before load() so main.qml can bind to "controller" while it is
  // being created.
  installControllerSupport(engine);

  const QUrl url(u"qrc:/Vortex/ui/main.qml"_s);

  // Exit cleanly if QML fails to load
  QObject::connect(
      &engine, &QQmlApplicationEngine::objectCreated, &app,
      [url](QObject *obj, const QUrl &objUrl) {
        if (!obj && url == objUrl)
          QCoreApplication::exit(-1);
      },
      Qt::QueuedConnection);

  engine.load(url);
  if (!engine.rootObjects().isEmpty())
    backgroundTrim.attach(&engine,
                          qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()));

  const int code = app.exec();

#ifdef _WIN32
  // "Keep tracking in the system tray": hand over to VortexTray.exe, which
  // carries on any game still running and watches for the next. The mutex
  // goes first, or the tray would see the launcher still up and leave. The
  // bridge has already checkpointed and let go of its sessions (aboutToQuit).
  if (launcherMutex)
    CloseHandle(launcherMutex);
  // An update going in takes the tray's place: VortexUpdater.exe replaces the
  // tray's exe too, and starts it, or the launcher, when it is done. Should it
  // not start, Vortex closes as it always does.
  const bool updating = code == 0 && updates.shouldInstall()
                        && updates.startUpdater(bridge.runInTray());
  if (code == 0 && !updating && updates.restarting()) {
    // Closed to be updated and it came to nothing: back up, where the update is
    // offered again.
    QProcess::startDetached(QCoreApplication::applicationFilePath(), {},
                            QCoreApplication::applicationDirPath());
  } else if (code == 0 && !updating && bridge.runInTray()) {
    const QString tray = QCoreApplication::applicationDirPath() + "/VortexTray.exe";
    if (QFile::exists(tray)) {
      const bool started = QProcess::startDetached(
          tray, {}, QCoreApplication::applicationDirPath());
      vlog::line("Tray", started ? "handing over to VortexTray.exe"
                                 : "could not start VortexTray.exe");
    } else {
      vlog::line("Tray", "VortexTray.exe is missing beside the launcher -- "
                         "nothing will track playtime until it is reopened");
    }
  }
#endif

  // Hands the Steam client its pipe back while everything it needs is still
  // loaded, rather than from a static destructor during process teardown.
  steam_internal_shutdown();
  return code;
}
