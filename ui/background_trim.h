#pragma once

#include <QObject>
#include <QPointer>
#include <QTimer>

class QQmlEngine;
class QQuickWindow;
class VortexBridge;

// Shrinks the launcher while nobody is looking at it, so a game it launched
// gets the memory instead.
//
// "Nobody is looking" is either of:
//   * the window is minimised or hidden, for kMinimisedDelayMs;
//   * a game started with PLAY is running (not just any library game: an
//     always-on app would make every maximised window count) and another
//     window -- the game -- has been in front of
//     the launcher, covering it on the same monitor, for kCoveredDelayMs. A
//     launcher left visible on a second screen beside the game is not covered,
//     so it keeps its covers.
//
// Then `backgrounded` turns true, which every cover in QML reads (coverThumb()
// in main.qml): each lets go of its image, RAM copy and GPU texture alike.
// Once QML has done so, the scene graph's caches are released, the JS heap is
// collected, the C++ heap compacted and the working set handed back to
// Windows. The first three free memory for good; the last only trims, so what
// Windows took back faults in again when the launcher is used -- the right
// trade while a game wants the RAM.
//
// The moment the launcher is active again, `backgrounded` drops and the
// covers on screen come back from their thumbnails.
class BackgroundTrim : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool backgrounded READ backgrounded NOTIFY backgroundedChanged)
public:
    explicit BackgroundTrim(VortexBridge *bridge, QObject *parent = nullptr);

    // The engine and the launcher's window, once QML has created it. Not in
    // the constructor: this object is declared before the engine, so that it
    // outlives the QML that binds to it.
    void attach(QQmlEngine *engine, QQuickWindow *window);

    bool backgrounded() const { return m_backgrounded; }

signals:
    void backgroundedChanged();

private:
    void reevaluate();
    void poll();
    void enter();
    void leave();
    void trim();
    bool minimisedOrHidden() const;
    bool coveredByAnotherWindow() const;

    QPointer<QQmlEngine> m_engine;
    VortexBridge *m_bridge;
    QPointer<QQuickWindow> m_window;
    QTimer m_minimisedTimer;   // single shot: minimised long enough
    QTimer m_coveredPoll;      // repeating while a game runs and we are not active
    int m_coveredPolls = 0;
    bool m_backgrounded = false;
};
