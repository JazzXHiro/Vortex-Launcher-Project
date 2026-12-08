#pragma once

#include <QMutex>
#include <QQuickAsyncImageProvider>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QThreadPool>

#include <atomic>

// Grid covers, served pre-scaled from disk: image://coverthumb/<encoded url>.
//
// The covers themselves are mostly SteamGridDB PNGs, 600x900 or larger and up
// to a megabyte each. sourceSize cannot shrink a PNG decode -- Qt decodes the
// whole file and then scales -- and QML runs every asynchronous Image through
// its one pixmap-reader thread. So a row of cards scrolling in decoded one
// cover after another, 10-30 ms apiece, and Qt's pixmap cache keeps so little
// of what scrolls out that coming back up decoded them all again.
//
// This provider decodes each cover once, at the size the card asks for, and
// keeps that as a small JPEG (PNG only when the art has real transparency) in
// cover_thumbs/ beside the exe. Every later load reads the ~40 KB thumbnail
// instead, on a pool of its own. Remote covers (http/https) go the same way:
// downloaded once, thumbnailed, and never fetched or decoded at full size
// again. Nothing is cached in memory beyond what Qt already holds for the
// cards on screen, so RAM does not grow with the library.
//
// The id is encodeURIComponent() of the original file:// or https:// URL;
// see coverThumb() in main.qml.
class CoverThumbProvider : public QQuickAsyncImageProvider {
    Q_OBJECT
public:
    CoverThumbProvider();
    ~CoverThumbProvider() override;

    QQuickImageResponse *requestImageResponse(const QString &id,
                                              const QSize &requestedSize) override;

    // Thumbnails the given covers in the background, so the first scroll
    // after a scan already reads thumbnails. width/height are the size the
    // cards will ask for, in device pixels. Only missing ones are made; a
    // later call abandons whatever an earlier one had not reached yet.
    Q_INVOKABLE void prewarm(const QStringList &urls, int width, int height);

    // Whether this cover's thumbnail was made this session and has not been
    // shown yet -- its first appearance, which the card fades in (see
    // CoverImage.qml). Answers true once per cover; every later load of it is
    // a thumbnail read and shows at once. `source` is the Image's source, an
    // image://coverthumb/ URL.
    Q_INVOKABLE bool takeFresh(const QString &source);

    // Called from the pool threads when a thumbnail is made.
    void markFresh(const QString &key);

private:
    QThreadPool m_decodePool;   // thumbnail reads, local decodes
    QThreadPool m_netPool;      // remote covers not yet thumbnailed
    QThreadPool m_backgroundPool;  // prewarm and housekeeping, one thread
    std::atomic_int m_prewarmGeneration{0};
    std::atomic_bool m_shuttingDown{false};
    QMutex m_freshMutex;
    QSet<QString> m_fresh;   // see takeFresh()
};
