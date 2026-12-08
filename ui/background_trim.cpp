#include "background_trim.h"
#include "vortex_bridge.h"
#include "vortex_log.h"

#include <QQmlEngine>
#include <QQuickWindow>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace {

constexpr int kMinimisedDelayMs = 5000;
constexpr int kCoveredPollMs = 5000;
// Polls in a row the launcher has to be covered for: about 10 s.
constexpr int kCoveredPollsNeeded = 2;
// Lets QML drop the covers (a binding pass and a frame) before the caches go.
constexpr int kTrimAfterMs = 500;

}  // namespace

BackgroundTrim::BackgroundTrim(VortexBridge *bridge, QObject *parent)
    : QObject(parent), m_bridge(bridge) {
    m_minimisedTimer.setSingleShot(true);
    m_minimisedTimer.setInterval(kMinimisedDelayMs);
    connect(&m_minimisedTimer, &QTimer::timeout, this, [this] {
        if (minimisedOrHidden())
            enter();
    });

    m_coveredPoll.setInterval(kCoveredPollMs);
    connect(&m_coveredPoll, &QTimer::timeout, this, &BackgroundTrim::poll);

    if (m_bridge)
        connect(m_bridge, &VortexBridge::launchStateChanged, this, &BackgroundTrim::reevaluate);
}

void BackgroundTrim::attach(QQmlEngine *engine, QQuickWindow *window) {
    m_engine = engine;
    m_window = window;
    if (!window)
        return;
    connect(window, &QWindow::visibilityChanged, this, &BackgroundTrim::reevaluate);
    connect(window, &QWindow::activeChanged, this, &BackgroundTrim::reevaluate);
    reevaluate();
}

bool BackgroundTrim::minimisedOrHidden() const {
    if (!m_window)
        return false;
    const QWindow::Visibility v = m_window->visibility();
    return v == QWindow::Minimized || v == QWindow::Hidden;
}

// Whether the window in front is not ours and covers all of ours on the same
// monitor: a fullscreen or maximised game over the launcher.
bool BackgroundTrim::coveredByAnotherWindow() const {
#ifdef _WIN32
    if (!m_window)
        return false;
    const HWND ours = reinterpret_cast<HWND>(m_window->winId());
    const HWND front = GetForegroundWindow();
    if (!front || front == ours)
        return false;
    if (MonitorFromWindow(front, MONITOR_DEFAULTTONULL)
        != MonitorFromWindow(ours, MONITOR_DEFAULTTONULL))
        return false;
    RECT frontRect{}, ourRect{};
    if (!GetWindowRect(front, &frontRect) || !GetWindowRect(ours, &ourRect))
        return false;
    // The visible part of ours, clipped to its monitor: a launcher hanging
    // off the edge is still covered by a game filling that screen.
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    if (GetMonitorInfo(MonitorFromWindow(ours, MONITOR_DEFAULTTONEAREST), &monitor))
        IntersectRect(&ourRect, &ourRect, &monitor.rcMonitor);
    return frontRect.left <= ourRect.left && frontRect.top <= ourRect.top
           && frontRect.right >= ourRect.right && frontRect.bottom >= ourRect.bottom;
#else
    return false;
#endif
}

void BackgroundTrim::reevaluate() {
    if (!m_window)
        return;

    if (minimisedOrHidden()) {
        m_coveredPoll.stop();
        m_coveredPolls = 0;
        if (!m_backgrounded && !m_minimisedTimer.isActive())
            m_minimisedTimer.start();
        return;
    }
    m_minimisedTimer.stop();

    // On screen and either in front, or behind something while no game runs
    // (merely behind another app, or restored without being focused): it can
    // be seen, so everything comes back and nothing is pending.
    const bool gameRunning = m_bridge && !m_bridge->playRunningGames().isEmpty();
    if (m_window->isActive() || !gameRunning) {
        m_coveredPoll.stop();
        m_coveredPolls = 0;
        leave();
        return;
    }

    // On screen, not in front, a game running: watch whether the game covers
    // it. The poll also runs while backgrounded, to notice it uncovered.
    if (!m_coveredPoll.isActive()) {
        m_coveredPolls = 0;
        m_coveredPoll.start();
    }
}

void BackgroundTrim::poll() {
    const bool gameRunning = m_bridge && !m_bridge->playRunningGames().isEmpty();
    if (!m_window || minimisedOrHidden() || m_window->isActive() || !gameRunning) {
        m_coveredPoll.stop();
        m_coveredPolls = 0;
        reevaluate();
        return;
    }
    const bool covered = coveredByAnotherWindow();
    if (m_backgrounded) {
        if (!covered) {
            m_coveredPolls = 0;
            leave();   // the game went away or moved: the launcher shows
        }
        return;
    }
    m_coveredPolls = covered ? m_coveredPolls + 1 : 0;
    if (m_coveredPolls >= kCoveredPollsNeeded)
        enter();
}

void BackgroundTrim::enter() {
    if (m_backgrounded)
        return;
    m_backgrounded = true;
    emit backgroundedChanged();
    QTimer::singleShot(kTrimAfterMs, this, &BackgroundTrim::trim);
}

void BackgroundTrim::leave() {
    if (!m_backgrounded)
        return;
    m_backgrounded = false;
    emit backgroundedChanged();
    vlog::line("Memory", std::string("Back in front: covers restored (visibility ")
                             + std::to_string(m_window ? int(m_window->visibility()) : -1)
                             + ", active " + (m_window && m_window->isActive() ? "yes" : "no") + ")");
}

void BackgroundTrim::trim() {
    if (!m_backgrounded)
        return;   // came back before the trim was due
    if (m_window)
        m_window->releaseResources();
    if (m_engine) {
        m_engine->trimComponentCache();
        m_engine->collectGarbage();
    }
#ifdef _WIN32
    HeapCompact(GetProcessHeap(), 0);
    SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1),
                             static_cast<SIZE_T>(-1));
#endif
    vlog::line("Memory", "In the background: covers released, memory trimmed");
}
