#ifndef TRAILER_PLAYLIST_SERVER_H
#define TRAILER_PLAYLIST_SERVER_H

// ─────────────────────────────────────────────────────────────────────────────
// trailer_playlist_server.h — hands Qt's player Steam trailers it can play.
//
// Steam's trailers are HLS: a master playlist listing the video four times
// over (1080p, 720p, 480p, 360p) plus a separate audio rendition, each a media
// playlist of 3-second fMP4 chunks. FFmpeg's HLS demuxer, as Qt drives it, has
// three problems with that shape:
//
//   - It downloads every chunk of every variant and plays only one of them,
//     so it is given a master listing a single variant.
//   - It cannot seek. After a seek it reopens the audio rendition only and
//     never the video, so the picture freezes for good.
//   - It fetches one chunk at a time, only when the decoder needs it. Steam's
//     CDN often takes 1-2 s just to start answering a chunk, so a 3-second
//     chunk regularly arrives after the one before it has finished playing,
//     and the picture stalls.
//
// So this serves everything from 127.0.0.1:
//
//   - Playlists: a master with one video variant and the audio, and media
//     playlists that start at any chunk. Seeking is then a fresh open of a
//     playlist starting at the chunk wanted (see seek()), which FFmpeg
//     handles fine.
//   - The chunks themselves. Each track being played keeps a window of chunks
//     from just behind the player to kAhead ahead, fetched from Steam a few at
//     a time in parallel, so the player's own request is normally answered
//     from memory.
//   - Quality. The variant a master lists is chosen from the throughput the
//     chunk downloads have actually achieved, 720p until there is a measure.
//     seek() says when that measure now calls for a lower variant than the
//     one playing, which the player uses to step down after a stall. That
//     is Auto; setQuality() can instead fix the variant by its height, and
//     then nothing steps down.
//
// It has to be real HTTP with .m3u8 URLs, because FFmpeg will not take an HLS
// playlist from a data: URL.
//
// Only masters the bridge registered are served, and only chunks their
// playlists list, so the endpoint cannot be used to fetch anything else. A
// master that cannot be fetched or understood answers with a redirect to
// Steam's original, so the worst case is the old behaviour.
// ─────────────────────────────────────────────────────────────────────────────

#include <QByteArray>
#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QMap>
#include <QObject>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantMap>
#include <functional>

class QNetworkAccessManager;
class QNetworkReply;
class QTcpServer;
class QTcpSocket;
class QTimer;

class TrailerPlaylistServer : public QObject {
    Q_OBJECT
public:
    TrailerPlaylistServer(QNetworkAccessManager *network, QObject *parent = nullptr);

    // The local URL to play `master` from, starting the server on first use.
    // `master` itself when the server cannot listen, so playback still works.
    QString localUrlFor(const QString &master);

    // Where to play `localUrl`'s trailer from to land at `positionMs`:
    // {url, offsetMs, durationMs, downgrade}, the URL starting at the chunk
    // holding that moment and offsetMs where that chunk starts, which the
    // player adds to its own position. downgrade is true when the URL would
    // play a lower variant than the last one handed out. Empty for a URL this
    // did not hand out, or before its playlists have been read.
    QVariantMap seek(const QString &localUrl, qint64 positionMs) const;

    // The picture height every master from now on lists the variant for: the
    // tallest at or below it, the shortest when none is. 0 is Auto, the
    // variant the measured throughput allows. Takes effect on the player's
    // next open of a master, so it reloads (through seek()) to apply it.
    void setQuality(int height) { m_quality = qMax(0, height); }
    int quality() const { return m_quality; }

    // What the quality menu offers for `localUrl`'s trailer: {heights, playing},
    // the variants' picture heights tallest first, and the height of the one
    // the last master listed (0 before any). Empty heights for a URL this did
    // not hand out, or before its master has been read.
    QVariantMap qualities(const QString &localUrl) const;

    // The page YouTubePlayer.qml loads, starting the server on first use;
    // empty when it cannot listen. Not a Steam trailer, but it needs the same
    // thing: a real http origin. Qt WebView's WebView2 backend ignores
    // loadHtml()'s base URL, so a page handed over that way is about:blank,
    // sends no Referer, and YouTube refuses to play in it (error 153).
    //
    // The host is "localhost", not 127.0.0.1: YouTube answers an IP-literal
    // Referer with error 150, "embedding not allowed". The page is a fixed
    // resource (ui/youtube_player.html) that takes the video id from its query
    // string and checks it, so nothing a request carries is echoed back.
    QString youtubePageUrl();

private:
    struct Media {
        QStringList head;                           // tags kept as they are
        QString map;                                // EXT-X-MAP, URI as %URI%
        QUrl mapUri;                                // Steam's init section
        QList<QPair<double, QUrl>> chunks;          // seconds, Steam's URI
    };
    // One of Steam's media playlists: a video variant or the audio.
    struct Track {
        QUrl playlist;
        qint64 bandwidth = 0;                       // video: BANDWIDTH
        int height = 0;                             // video: RESOLUTION's, 0 if none
        QString inf;                                // video: EXT-X-STREAM-INF
        Media media;
        bool loaded = false;
        bool loading = false;
        QList<std::function<void(bool)>> waiting;
    };
    struct Trailer {
        QString master;
        bool loaded = false;
        bool loading = false;
        QList<std::function<void(bool)>> waiting;
        QStringList masterHead;
        QString audioMedia;                         // EXT-X-MEDIA line, URI as %URI%
        QList<Track> video;                         // highest bandwidth first
        Track audio;                                // playlist empty when none
        int served = -1;                            // variant the last master listed
    };
    using SegmentDone = std::function<void(bool, const QByteArray &)>;
    struct Segment {
        QByteArray data;
        bool done = false;
        QNetworkReply *reply = nullptr;             // while fetching
        int attempts = 0;
        QList<SegmentDone> waiting;
    };
    // The chunks of one track being played: from just behind its player to
    // kAhead in front, plus the init section as chunk -1.
    struct Buffer {
        int id = 0;
        QString track;                              // "v<variant>" or "a"
        int cursor = 0;
        qint64 lastUsed = 0;
        QMap<int, Segment> segments;
    };

    QNetworkAccessManager  *m_network;
    QTcpServer             *m_server = nullptr;
    QTimer                 *m_sweep = nullptr;
    QHash<QString, int>     m_ids;                  // master URL -> id
    QHash<int, Trailer>     m_trailers;
    QHash<QString, Buffer>  m_buffers;              // "<id>/<track>"

    // Throughput of chunk downloads: bytes received over the time at least
    // one was in flight, halved now and then so it follows the connection.
    QElapsedTimer           m_clock;
    int                     m_inFlight = 0;
    qint64                  m_lastTick = 0;
    qint64                  m_busyMs = 0;
    qint64                  m_busyBytes = 0;
    int                     m_quality = 0;          // fixed height, 0 for Auto

    bool ensureListening();
    const Trailer *trailerFor(const QString &localUrl, int *id = nullptr) const;
    QString urlFor(int id, int chunk, const QString &document) const;
    QString segmentUrl(int id, const QString &track, int index) const;
    void handleConnection(QTcpSocket *socket);
    void servePlaylist(QTcpSocket *socket, int id, int chunk, const QString &document);
    void serveSegment(QTcpSocket *socket, int id, const QString &track, int index,
                      const QByteArray &head);

    void loadTrailer(int id, std::function<void(bool)> done);
    void finishTrailer(int id, bool ok);
    void loadTrack(int id, const QString &track, std::function<void(bool)> done);
    static Track *trackFor(Trailer &trailer, const QString &track);
    static const Media *timing(const Trailer &trailer);

    // Chunk buffering.
    Buffer &focus(int id, const QString &track, bool exclusive);
    void moveCursor(const QString &key, int chunk);
    void pump(const QString &key);
    void getSegment(const QString &key, int index, SegmentDone done);
    void startFetch(const QString &key, int index);
    void dropBuffer(const QString &key);
    void sweep();

    // Quality.
    void tick();
    double throughput() const;                      // bits/s, -1 if unknown
    int pick(const Trailer &trailer) const;

    void fetch(const QUrl &url, std::function<void(bool, QByteArray)> done);
    bool parseMaster(Trailer &trailer, const QByteArray &text) const;
    static bool parseMedia(Media &media, const QByteArray &text, const QUrl &base);
    QByteArray renderMedia(int id, const QString &track, const Media &media, int first) const;
    static int chunkAt(const Media &media, double seconds);
    static double startOf(const Media &media, int chunk);
    static void reply(QTcpSocket *socket, const QByteArray &status,
                      const QByteArray &headers, const QByteArray &body = {});
};

#endif // TRAILER_PLAYLIST_SERVER_H
