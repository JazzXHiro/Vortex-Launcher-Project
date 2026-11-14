#include "trailer_playlist_server.h"

#include <QFile>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <algorithm>
#include <chrono>
#include <memory>

#include "vortex_log.h"

namespace {

const QByteArray kPlaylistType = "Content-Type: application/vnd.apple.mpegurl\r\n";

// Chunks fetched in front of the player's own request: 15 s of a trailer.
constexpr int kAhead = 5;
// Chunk fetches in flight at once per track. Steam's CDN is slow to start
// answering but fast once it does, so a few at a time keep well ahead.
constexpr int kVideoParallel = 3;
constexpr int kAudioParallel = 2;
// Tries per chunk before the player's request is failed.
constexpr int kAttempts = 3;
// A fetch that receives nothing for this long is abandoned and retried.
constexpr int kStallTimeoutMs = 10000;
// A buffer its player has not asked anything of for this long is let go: the
// lightbox was closed, or the player moved on to another track.
constexpr qint64 kIdleMs = 60000;

// Throughput is only measured while this many fetches overlap. One fetch on
// its own mostly measures how long the CDN takes to start answering, which
// says little about how much the connection can carry.
constexpr int kSaturated = 3;
constexpr qint64 kMinMeasureBytes = 1 << 20;
constexpr qint64 kHalveAfterMs = 30000;
// The share of the measured throughput a variant's BANDWIDTH may take, and
// the budget before anything has been measured (720p, which starts quickly).
constexpr double kHeadroom = 0.75;
constexpr double kDefaultBudget = 3.0e6;

QString absolute(const QUrl &base, const QString &uri) {
    return base.resolved(QUrl(uri)).toString(QUrl::FullyEncoded);
}

QString bufferKey(int id, const QString &track) {
    return QString::number(id) + '/' + track;
}

std::string mbps(double bitsPerSecond) {
    return QString::number(bitsPerSecond / 1e6, 'f', 1).toStdString() + " Mbps";
}

} // namespace

TrailerPlaylistServer::TrailerPlaylistServer(QNetworkAccessManager *network, QObject *parent)
    : QObject(parent), m_network(network) {
    m_clock.start();
}

QString TrailerPlaylistServer::localUrlFor(const QString &master) {
    if (master.isEmpty() || !ensureListening())
        return master;

    int id = m_ids.value(master, 0);
    if (id == 0) {
        id = int(m_ids.size()) + 1;
        m_ids.insert(master, id);
        m_trailers[id].master = master;
    }
    return urlFor(id, 0, "master");
}

QString TrailerPlaylistServer::youtubePageUrl() {
    if (!ensureListening())
        return {};
    return QStringLiteral("http://localhost:%1/youtube.html").arg(m_server->serverPort());
}

QString TrailerPlaylistServer::urlFor(int id, int chunk, const QString &document) const {
    return QStringLiteral("http://127.0.0.1:%1/trailer/%2/%3/%4.m3u8")
        .arg(m_server->serverPort()).arg(id).arg(chunk).arg(document);
}

QString TrailerPlaylistServer::segmentUrl(int id, const QString &track, int index) const {
    return QStringLiteral("http://127.0.0.1:%1/trailer/%2/seg/%3/%4.m4s")
        .arg(m_server->serverPort()).arg(id).arg(track)
        .arg(index < 0 ? QStringLiteral("init") : QString::number(index));
}

// The trailer a URL this handed out plays, with its id; null for any other URL.
const TrailerPlaylistServer::Trailer *TrailerPlaylistServer::trailerFor(const QString &localUrl, int *id) const {
    static const QRegularExpression ours(QStringLiteral("^http://127\\.0\\.0\\.1:\\d+/trailer/(\\d+)/"));
    const QRegularExpressionMatch match = ours.match(localUrl);
    if (!match.hasMatch() || !m_server)
        return nullptr;
    const int found = match.captured(1).toInt();
    const auto trailer = m_trailers.constFind(found);
    if (trailer == m_trailers.constEnd())
        return nullptr;
    if (id)
        *id = found;
    return &*trailer;
}

QVariantMap TrailerPlaylistServer::qualities(const QString &localUrl) const {
    QVariantList heights;
    int playing = 0;
    if (const Trailer *trailer = trailerFor(localUrl); trailer && trailer->loaded) {
        for (const Track &video : trailer->video)
            if (video.height > 0 && !heights.contains(video.height))
                heights << video.height;
        if (trailer->served >= 0 && trailer->served < trailer->video.size())
            playing = trailer->video.at(trailer->served).height;
    }
    QVariantMap result;
    result["heights"] = heights;
    result["playing"] = playing;
    return result;
}

QVariantMap TrailerPlaylistServer::seek(const QString &localUrl, qint64 positionMs) const {
    int id = 0;
    const Trailer *trailer = trailerFor(localUrl, &id);
    if (!trailer || !trailer->loaded)
        return {};
    const Media *video = timing(*trailer);
    if (!video)
        return {};

    const int chunk = chunkAt(*video, qMax<qint64>(0, positionMs) / 1000.0);
    QVariantMap result;
    result["url"]        = urlFor(id, chunk, "master");
    result["offsetMs"]   = qRound64(startOf(*video, chunk) * 1000.0);
    result["durationMs"] = qRound64(startOf(*video, int(video->chunks.size())) * 1000.0);
    // A higher index is a lower variant. Never with a fixed quality: the
    // viewer chose it, stalls and all.
    result["downgrade"]  = m_quality == 0 && trailer->served >= 0 && pick(*trailer) > trailer->served;
    return result;
}

bool TrailerPlaylistServer::ensureListening() {
    if (m_server)
        return m_server->isListening();
    m_server = new QTcpServer(this);
    // Loopback only, on whatever port is free.
    if (!m_server->listen(QHostAddress::LocalHost, 0))
        return false;
    connect(m_server, &QTcpServer::newConnection, this, [this]() {
        while (QTcpSocket *socket = m_server->nextPendingConnection())
            handleConnection(socket);
    });
    m_sweep = new QTimer(this);
    m_sweep->setInterval(10000);
    connect(m_sweep, &QTimer::timeout, this, &TrailerPlaylistServer::sweep);
    m_sweep->start();
    return true;
}

void TrailerPlaylistServer::handleConnection(QTcpSocket *socket) {
    connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
    connect(socket, &QTcpSocket::readyRead, this, [this, socket]() {
        // One request per connection; wait for the end of the headers so the
        // reply does not race them.
        const QByteArray head = socket->peek(8192);
        if (!head.contains("\r\n\r\n")) {
            if (head.size() >= 8192)
                reply(socket, "400 Bad Request", {});
            return;
        }
        socket->readAll();
        disconnect(socket, &QTcpSocket::readyRead, this, nullptr);

        static const QRegularExpression playlist(
            QStringLiteral("^GET /trailer/(\\d+)/(\\d+)/(master|video\\d+|audio)\\.m3u8[ ?]"));
        static const QRegularExpression segment(
            QStringLiteral("^GET /trailer/(\\d+)/seg/(v\\d+|a)/(init|\\d+)\\.m4s[ ?]"));
        static const QRegularExpression youtube(QStringLiteral("^GET /youtube\\.html[ ?]"));
        const QString line = QString::fromLatin1(head.left(head.indexOf("\r\n")));

        if (youtube.match(line).hasMatch()) {
            // See youtubePageUrl().
            QFile page(QStringLiteral(":/Vortex/ui/youtube_player.html"));
            if (page.open(QIODevice::ReadOnly)) {
                reply(socket, "200 OK",
                      "Content-Type: text/html; charset=utf-8\r\n"
                      "Cache-Control: no-store\r\n",
                      page.readAll());
                return;
            }
        } else if (const QRegularExpressionMatch match = playlist.match(line); match.hasMatch()) {
            const int id = match.captured(1).toInt();
            if (m_trailers.contains(id)) {
                servePlaylist(socket, id, match.captured(2).toInt(), match.captured(3));
                return;
            }
        } else if (const QRegularExpressionMatch chunk = segment.match(line); chunk.hasMatch()) {
            const int id = chunk.captured(1).toInt();
            if (m_trailers.contains(id)) {
                const QString index = chunk.captured(3);
                serveSegment(socket, id, chunk.captured(2), index == "init" ? -1 : index.toInt(), head);
                return;
            }
        }
        reply(socket, "404 Not Found", {});
    });
}

void TrailerPlaylistServer::servePlaylist(QTcpSocket *socket, int id, int chunk, const QString &document) {
    // Guards a player that gave up on the socket before Steam answered.
    QPointer<QTcpSocket> guarded(socket);
    loadTrailer(id, [this, guarded, id, chunk, document](bool ok) {
        if (!guarded)
            return;
        Trailer &trailer = m_trailers[id];
        if (!ok) {
            // The master falls back to Steam's own, which plays (without
            // seeking); the media playlists only exist once it has loaded.
            if (document == "master")
                reply(guarded, "302 Found", "Location: " + QUrl(trailer.master).toEncoded() + "\r\n");
            else
                reply(guarded, "502 Bad Gateway", {});
            return;
        }
        const Media *clock = timing(trailer);
        if (!clock || chunk >= clock->chunks.size()) {
            reply(guarded, "404 Not Found", {});
            return;
        }

        if (document == "master") {
            const int variant = pick(trailer);
            if (variant != trailer.served) {
                const double measured = throughput();
                vlog::line("trailer", "Trailer " + std::to_string(id) + ": "
                           + trailer.video.at(variant).inf.section("RESOLUTION=", 1).section(',', 0, 0).toStdString()
                           + " (" + mbps(double(trailer.video.at(variant).bandwidth)) + "), "
                           + (m_quality > 0 ? "fixed at " + std::to_string(m_quality) + "p"
                              : measured > 0 ? "measured " + mbps(measured)
                                             : std::string("nothing measured yet")));
            }
            trailer.served = variant;
            const QString video = "video" + QString::number(variant);
            // Have the variant's playlist ready by the time the player asks.
            loadTrack(id, "v" + QString::number(variant), [](bool) {});

            // Relative URIs, so they resolve against this same chunk's folder.
            QStringList lines = trailer.masterHead;
            if (!trailer.audioMedia.isEmpty())
                lines << QString(trailer.audioMedia).replace("%URI%", "audio.m3u8");
            lines << trailer.video.at(variant).inf << video + ".m3u8";
            reply(guarded, "200 OK", kPlaylistType, (lines.join('\n') + '\n').toUtf8());
            return;
        }

        // The tracks' chunks need not line up with each other; each starts at
        // the one holding the moment the timing track's chunk starts.
        const QString track = document == "audio" ? QStringLiteral("a") : "v" + document.mid(5);
        const double start = startOf(*clock, chunk);
        loadTrack(id, track, [this, guarded, id, track, start](bool ok) {
            if (!guarded)
                return;
            Track *media = trackFor(m_trailers[id], track);
            if (!ok || !media) {
                reply(guarded, "502 Bad Gateway", {});
                return;
            }
            const int first = chunkAt(media->media, start);
            const QByteArray body = renderMedia(id, track, media->media, first);
            // A player opening a playlist is a new stream: whatever else was
            // being buffered is not wanted any more. Start on its chunks now.
            focus(id, track, true);
            moveCursor(bufferKey(id, track), first);
            reply(guarded, "200 OK", kPlaylistType, body);
        });
    });
}

void TrailerPlaylistServer::serveSegment(QTcpSocket *socket, int id, const QString &track, int index,
                                         const QByteArray &head) {
    // FFmpeg asks for "bytes=0-" as a matter of course, and for the rest of a
    // chunk when a connection drops part-way.
    static const QRegularExpression rangeHeader(QStringLiteral("\r\nRange:\\s*bytes=(\\d+)-(\\d*)"),
                                                QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch range = rangeHeader.match(QString::fromLatin1(head));
    const qint64 from = range.hasMatch() ? range.captured(1).toLongLong() : -1;
    const qint64 to = range.hasMatch() && !range.captured(2).isEmpty() ? range.captured(2).toLongLong() : -1;
    const QByteArray type = track == "a" ? "Content-Type: audio/mp4\r\n" : "Content-Type: video/mp4\r\n";

    QPointer<QTcpSocket> guarded(socket);
    const SegmentDone send = [guarded, from, to, type](bool ok, const QByteArray &data) {
        if (!guarded)
            return;
        if (!ok) {
            reply(guarded, "502 Bad Gateway", {});
            return;
        }
        const QByteArray headers = type + "Accept-Ranges: bytes\r\n";
        if (from < 0) {
            reply(guarded, "200 OK", headers, data);
            return;
        }
        const qint64 size = data.size();
        if (from >= size) {
            reply(guarded, "416 Range Not Satisfiable", "Content-Range: bytes */" + QByteArray::number(size) + "\r\n");
            return;
        }
        const qint64 end = to < 0 || to >= size ? size - 1 : to;
        reply(guarded, "206 Partial Content",
              headers + "Content-Range: bytes " + QByteArray::number(from) + '-' + QByteArray::number(end)
                  + '/' + QByteArray::number(size) + "\r\n",
              data.mid(from, end - from + 1));
    };

    loadTrailer(id, [this, guarded, id, track, index, send](bool ok) {
        if (!guarded)
            return;
        if (!ok) {
            send(false, {});
            return;
        }
        if (!trackFor(m_trailers[id], track)) {
            reply(guarded, "404 Not Found", {});
            return;
        }
        loadTrack(id, track, [this, guarded, id, track, index, send](bool ok) {
            if (!guarded)
                return;
            const Track *media = trackFor(m_trailers[id], track);
            if (!ok) {
                send(false, {});
                return;
            }
            if (!media || (index < 0 ? media->media.mapUri.isEmpty() : index >= media->media.chunks.size())) {
                reply(guarded, "404 Not Found", {});
                return;
            }
            // Not exclusive: a player being torn down after a seek may still
            // ask for a chunk or two of the stream it was playing, and that
            // must not throw away the buffer of the one replacing it.
            focus(id, track, false);
            const QString key = bufferKey(id, track);
            if (index >= 0)
                moveCursor(key, index);
            getSegment(key, index, send);
        });
    });
}

// Reads the master and the playlists of the video variant it would play and
// of the audio, then answers everyone who asked meanwhile. A failure is not
// remembered, so the next request tries again.
void TrailerPlaylistServer::loadTrailer(int id, std::function<void(bool)> done) {
    Trailer &trailer = m_trailers[id];
    if (trailer.loaded) {
        done(true);
        return;
    }
    trailer.waiting << std::move(done);
    if (trailer.loading)
        return;
    trailer.loading = true;

    fetch(QUrl(trailer.master), [this, id](bool ok, const QByteArray &text) {
        Trailer &trailer = m_trailers[id];
        if (!ok || !parseMaster(trailer, text)) {
            finishTrailer(id, false);
            return;
        }
        const bool audio = !trailer.audio.playlist.isEmpty();
        const auto remaining = std::make_shared<int>(audio ? 2 : 1);
        const auto failed = std::make_shared<bool>(false);
        const auto one = [this, id, remaining, failed](bool ok) {
            if (!ok)
                *failed = true;
            if (--*remaining == 0)
                finishTrailer(id, !*failed);
        };
        loadTrack(id, "v" + QString::number(pick(trailer)), one);
        if (audio)
            loadTrack(id, "a", one);
    });
}

void TrailerPlaylistServer::finishTrailer(int id, bool ok) {
    Trailer &trailer = m_trailers[id];
    trailer.loading = false;
    trailer.loaded = ok;
    const QList<std::function<void(bool)>> waiting = std::move(trailer.waiting);
    trailer.waiting.clear();
    for (const auto &done : waiting)
        done(ok);
}

void TrailerPlaylistServer::loadTrack(int id, const QString &track, std::function<void(bool)> done) {
    const auto trailer = m_trailers.find(id);
    Track *media = trailer == m_trailers.end() ? nullptr : trackFor(*trailer, track);
    if (!media) {
        done(false);
        return;
    }
    if (media->loaded) {
        done(true);
        return;
    }
    media->waiting << std::move(done);
    if (media->loading)
        return;
    media->loading = true;

    const QUrl url = media->playlist;
    fetch(url, [this, id, track, url](bool ok, const QByteArray &text) {
        const auto trailer = m_trailers.find(id);
        Track *media = trailer == m_trailers.end() ? nullptr : trackFor(*trailer, track);
        if (!media)
            return;
        media->loading = false;
        media->loaded = ok && parseMedia(media->media, text, url);
        const bool loaded = media->loaded;
        const QList<std::function<void(bool)>> waiting = std::move(media->waiting);
        media->waiting.clear();
        for (const auto &done : waiting)
            done(loaded);
    });
}

TrailerPlaylistServer::Track *TrailerPlaylistServer::trackFor(Trailer &trailer, const QString &track) {
    if (track == "a")
        return trailer.audio.playlist.isEmpty() ? nullptr : &trailer.audio;
    if (!track.startsWith('v'))
        return nullptr;
    bool ok = false;
    const int variant = track.mid(1).toInt(&ok);
    return ok && variant >= 0 && variant < trailer.video.size() ? &trailer.video[variant] : nullptr;
}

// The chunk times seek() and the playlists count in: any loaded video
// variant's, as Steam cuts them all at the same moments.
const TrailerPlaylistServer::Media *TrailerPlaylistServer::timing(const Trailer &trailer) {
    for (const Track &video : trailer.video)
        if (video.loaded)
            return &video.media;
    return nullptr;
}

// ── Chunk buffering ─────────────────────────────────────────────────────────

TrailerPlaylistServer::Buffer &TrailerPlaylistServer::focus(int id, const QString &track, bool exclusive) {
    if (exclusive) {
        // Other trailers' buffers, and this trailer's other video variants.
        QStringList drop;
        for (auto it = m_buffers.cbegin(); it != m_buffers.cend(); ++it)
            if (it->id != id || (track != "a" && it->track != "a" && it->track != track))
                drop << it.key();
        for (const QString &key : drop)
            dropBuffer(key);
    }
    Buffer &buffer = m_buffers[bufferKey(id, track)];
    buffer.id = id;
    buffer.track = track;
    buffer.lastUsed = m_clock.elapsed();
    return buffer;
}

// The player has reached `chunk`: let go of what is behind it (keeping the one
// before, which a dropped connection may ask for again) and fetch ahead.
void TrailerPlaylistServer::moveCursor(const QString &key, int chunk) {
    const auto buffer = m_buffers.find(key);
    if (buffer == m_buffers.end())
        return;
    buffer->cursor = chunk;
    buffer->lastUsed = m_clock.elapsed();

    QList<QNetworkReply *> abandoned;
    for (auto it = buffer->segments.begin(); it != buffer->segments.end();) {
        const int index = it.key();
        if (index < 0 || (index >= chunk - 1 && index <= chunk + kAhead) || !it->waiting.isEmpty()) {
            ++it;
            continue;
        }
        if (it->reply)
            abandoned << it->reply;
        it = buffer->segments.erase(it);
    }
    for (QNetworkReply *reply : abandoned)
        reply->abort();
    pump(key);
}

// Starts fetches for the window in front of the cursor, init section first,
// up to the track's limit of fetches in flight.
void TrailerPlaylistServer::pump(const QString &key) {
    const auto buffer = m_buffers.find(key);
    if (buffer == m_buffers.end())
        return;
    const auto trailer = m_trailers.find(buffer->id);
    const Track *media = trailer == m_trailers.end() ? nullptr : trackFor(*trailer, buffer->track);
    if (!media || !media->loaded)
        return;

    const int limit = buffer->track == "a" ? kAudioParallel : kVideoParallel;
    int busy = 0;
    for (const Segment &segment : std::as_const(buffer->segments))
        if (segment.reply)
            ++busy;

    QList<int> wanted;
    if (!media->media.mapUri.isEmpty())
        wanted << -1;
    const int last = qMin(buffer->cursor + kAhead, int(media->media.chunks.size()) - 1);
    for (int index = qMax(0, buffer->cursor); index <= last; ++index)
        wanted << index;

    for (const int index : std::as_const(wanted)) {
        if (busy >= limit)
            break;
        const Segment &segment = buffer->segments[index];
        if (segment.done || segment.reply || segment.attempts >= kAttempts)
            continue;
        startFetch(key, index);
        ++busy;
    }
}

void TrailerPlaylistServer::getSegment(const QString &key, int index, SegmentDone done) {
    const auto buffer = m_buffers.find(key);
    if (buffer == m_buffers.end()) {
        done(false, {});
        return;
    }
    Segment &segment = buffer->segments[index];
    if (segment.done) {
        done(true, segment.data);
        return;
    }
    segment.waiting << std::move(done);
    // Asked for outright, so fetched whatever the window and the limit say,
    // and given fresh tries if earlier ones ran out.
    if (!segment.reply) {
        segment.attempts = 0;
        startFetch(key, index);
    }
}

void TrailerPlaylistServer::startFetch(const QString &key, int index) {
    const auto buffer = m_buffers.find(key);
    if (buffer == m_buffers.end())
        return;
    const auto trailer = m_trailers.find(buffer->id);
    const Track *media = trailer == m_trailers.end() ? nullptr : trackFor(*trailer, buffer->track);
    if (!media || index >= media->media.chunks.size())
        return;

    QNetworkRequest request(index < 0 ? media->media.mapUri : media->media.chunks.at(index).second);
    request.setHeader(QNetworkRequest::UserAgentHeader, "VortexLauncher/1.0");
    request.setTransferTimeout(std::chrono::milliseconds(kStallTimeoutMs));
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    request.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);

    tick();
    ++m_inFlight;
    QNetworkReply *reply = m_network->get(request);
    buffer->segments[index].reply = reply;

    connect(reply, &QNetworkReply::downloadProgress, this, [this, reply](qint64 received, qint64) {
        tick();
        const qint64 counted = reply->property("vortexCounted").toLongLong();
        if (m_inFlight >= kSaturated)
            m_busyBytes += received - counted;
        reply->setProperty("vortexCounted", received);
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, key, index]() {
        reply->deleteLater();
        tick();
        --m_inFlight;

        // Let go of meanwhile (the player moved on, or the buffer was dropped).
        const auto buffer = m_buffers.find(key);
        if (buffer == m_buffers.end())
            return;
        const auto segment = buffer->segments.find(index);
        if (segment == buffer->segments.end() || segment->reply != reply)
            return;
        segment->reply = nullptr;

        const bool ok = reply->error() == QNetworkReply::NoError;
        if (ok) {
            segment->data = reply->readAll();
            segment->done = true;
            segment->attempts = 0;
        } else {
            ++segment->attempts;
            const bool wanted = !segment->waiting.isEmpty() || index < 0
                                || (index >= buffer->cursor - 1 && index <= buffer->cursor + kAhead);
            vlog::line("trailer", "Chunk " + key.toStdString() + "/" + std::to_string(index) + " try "
                       + std::to_string(segment->attempts) + " failed: " + reply->errorString().toStdString());
            if (wanted && segment->attempts < kAttempts) {
                startFetch(key, index);
                return;
            }
        }
        const QList<SegmentDone> waiting = std::move(segment->waiting);
        segment->waiting.clear();
        const QByteArray data = segment->data;
        for (const SegmentDone &done : waiting)
            done(ok, data);
        pump(key);
    });
}

void TrailerPlaylistServer::dropBuffer(const QString &key) {
    const auto it = m_buffers.find(key);
    if (it == m_buffers.end())
        return;
    const Buffer buffer = std::move(*it);
    m_buffers.erase(it);
    for (const Segment &segment : buffer.segments) {
        if (segment.reply)
            segment.reply->abort();
        for (const SegmentDone &done : segment.waiting)
            done(false, {});
    }
}

void TrailerPlaylistServer::sweep() {
    const qint64 now = m_clock.elapsed();
    QStringList idle;
    for (auto it = m_buffers.cbegin(); it != m_buffers.cend(); ++it)
        if (now - it->lastUsed > kIdleMs)
            idle << it.key();
    for (const QString &key : idle)
        dropBuffer(key);
}

// ── Quality ─────────────────────────────────────────────────────────────────

// Counts the time since the last call as busy if enough fetches overlapped
// through it. Called before every change to m_inFlight and on every progress.
void TrailerPlaylistServer::tick() {
    const qint64 now = m_clock.elapsed();
    if (m_inFlight >= kSaturated)
        m_busyMs += now - m_lastTick;
    m_lastTick = now;
    if (m_busyMs > kHalveAfterMs) {
        m_busyMs /= 2;
        m_busyBytes /= 2;
    }
}

double TrailerPlaylistServer::throughput() const {
    const qint64 busy = m_busyMs + (m_inFlight >= kSaturated ? m_clock.elapsed() - m_lastTick : 0);
    if (m_busyBytes < kMinMeasureBytes || busy < 1000)
        return -1;
    return double(m_busyBytes) * 8000.0 / double(busy);
}

// With a fixed quality, the tallest variant at or below it. On Auto, the best
// variant the connection can carry with room to spare. The lowest when none
// fits either way.
int TrailerPlaylistServer::pick(const Trailer &trailer) const {
    if (m_quality > 0) {
        for (int i = 0; i < trailer.video.size(); ++i)
            if (trailer.video.at(i).height > 0 && trailer.video.at(i).height <= m_quality)
                return i;
        return int(trailer.video.size()) - 1;
    }
    const double measured = throughput();
    const double budget = measured > 0 ? measured * kHeadroom : kDefaultBudget;
    for (int i = 0; i < trailer.video.size(); ++i)
        if (double(trailer.video.at(i).bandwidth) <= budget)
            return i;
    return int(trailer.video.size()) - 1;
}

// ── Playlists ───────────────────────────────────────────────────────────────

void TrailerPlaylistServer::fetch(const QUrl &url, std::function<void(bool, QByteArray)> done) {
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, "VortexLauncher/1.0");
    request.setTransferTimeout(std::chrono::milliseconds(kStallTimeoutMs));
    QNetworkReply *reply = m_network->get(request);
    connect(reply, &QNetworkReply::finished, this, [reply, done = std::move(done)]() {
        reply->deleteLater();
        const bool ok = reply->error() == QNetworkReply::NoError;
        done(ok, ok ? reply->readAll() : QByteArray());
    });
}

// Keeps every video variant, best first, and the audio rendition, and finds
// where their media playlists are. False if the master is not the shape
// expected.
bool TrailerPlaylistServer::parseMaster(Trailer &trailer, const QByteArray &text) const {
    static const QRegularExpression uriAttr(QStringLiteral("URI=\"([^\"]*)\""));
    static const QRegularExpression bandwidthAttr(QStringLiteral("[:,]BANDWIDTH=(\\d+)"));
    static const QRegularExpression resolutionAttr(QStringLiteral("[:,]RESOLUTION=\\d+x(\\d+)"));

    const QUrl base(trailer.master);
    const QStringList lines = QString::fromUtf8(text).split('\n');
    if (lines.isEmpty() || !lines.first().trimmed().startsWith("#EXTM3U"))
        return false;

    QStringList head;
    QList<Track> video;
    QString audioMedia, audioUri;
    for (int i = 0; i < lines.size(); ++i) {
        const QString line = lines.at(i).trimmed();
        if (line.startsWith("#EXT-X-STREAM-INF:")) {
            // The variant's URI is the next line that is not a tag.
            int next = i + 1;
            while (next < lines.size()
                   && (lines.at(next).trimmed().isEmpty() || lines.at(next).trimmed().startsWith('#')))
                ++next;
            if (next >= lines.size())
                break;
            Track variant;
            variant.playlist = QUrl(absolute(base, lines.at(next).trimmed()));
            variant.bandwidth = bandwidthAttr.match(line).captured(1).toLongLong();
            variant.height = resolutionAttr.match(line).captured(1).toInt();
            variant.inf = line;
            video << variant;
            i = next;
        } else if (line.startsWith("#EXT-X-MEDIA:")) {
            const QRegularExpressionMatch uri = uriAttr.match(line);
            if (line.contains("TYPE=AUDIO") && uri.hasMatch() && audioMedia.isEmpty()) {
                audioUri = absolute(base, uri.captured(1));
                audioMedia = QString(line).replace(uri.capturedStart(1), uri.capturedLength(1), "%URI%");
            }
        } else if (line.startsWith('#') && !line.startsWith("#EXT-X-I-FRAME-STREAM-INF")) {
            head << line;
        }
    }
    if (video.isEmpty())
        return false;
    std::stable_sort(video.begin(), video.end(),
                     [](const Track &a, const Track &b) { return a.bandwidth > b.bandwidth; });

    trailer.masterHead = head;
    trailer.video = video;
    trailer.audioMedia = audioMedia;
    trailer.audio = Track();
    trailer.audio.playlist = audioUri.isEmpty() ? QUrl() : QUrl(audioUri);
    return true;
}

// A media playlist as its tags, init section and chunks, with Steam's URIs
// made absolute for fetching them from here.
bool TrailerPlaylistServer::parseMedia(Media &media, const QByteArray &text, const QUrl &base) {
    static const QRegularExpression uriAttr(QStringLiteral("URI=\"([^\"]*)\""));
    static const QRegularExpression extinf(QStringLiteral("^#EXTINF:([0-9.]+)"));

    media = Media();
    const QStringList lines = QString::fromUtf8(text).split('\n');
    double duration = -1;
    for (const QString &raw : lines) {
        const QString line = raw.trimmed();
        if (line.isEmpty())
            continue;
        if (line.startsWith("#EXTINF:")) {
            duration = extinf.match(line).captured(1).toDouble();
        } else if (!line.startsWith('#')) {
            if (duration >= 0)
                media.chunks.append({ duration, base.resolved(QUrl(line)) });
            duration = -1;
        } else if (line.startsWith("#EXT-X-MAP:")) {
            const QRegularExpressionMatch uri = uriAttr.match(line);
            if (uri.hasMatch()) {
                media.mapUri = base.resolved(QUrl(uri.captured(1)));
                media.map = QString(line).replace(uri.capturedStart(1), uri.capturedLength(1), "%URI%");
            }
        } else if (!line.startsWith("#EXT-X-MEDIA-SEQUENCE") && !line.startsWith("#EXT-X-ENDLIST")) {
            media.head << line;
        }
    }
    return !media.chunks.isEmpty();
}

// The playlist from chunk `first` on, every chunk served from here.
QByteArray TrailerPlaylistServer::renderMedia(int id, const QString &track, const Media &media, int first) const {
    QStringList lines = media.head;
    lines << QStringLiteral("#EXT-X-MEDIA-SEQUENCE:%1").arg(first);
    if (!media.map.isEmpty())
        lines << QString(media.map).replace("%URI%", segmentUrl(id, track, -1));
    for (int i = first; i < media.chunks.size(); ++i)
        lines << QStringLiteral("#EXTINF:%1,").arg(media.chunks.at(i).first) << segmentUrl(id, track, i);
    lines << "#EXT-X-ENDLIST";
    return (lines.join('\n') + '\n').toUtf8();
}

// The chunk holding `seconds`, or the last one past the end.
int TrailerPlaylistServer::chunkAt(const Media &media, double seconds) {
    double start = 0;
    for (int i = 0; i < media.chunks.size(); ++i) {
        start += media.chunks.at(i).first;
        if (seconds < start - 0.001)
            return i;
    }
    return qMax(0, int(media.chunks.size()) - 1);
}

double TrailerPlaylistServer::startOf(const Media &media, int chunk) {
    double start = 0;
    for (int i = 0; i < chunk && i < media.chunks.size(); ++i)
        start += media.chunks.at(i).first;
    return start;
}

void TrailerPlaylistServer::reply(QTcpSocket *socket, const QByteArray &status,
                                  const QByteArray &headers, const QByteArray &body) {
    socket->write("HTTP/1.1 " + status + "\r\n" + headers
                  + "Content-Length: " + QByteArray::number(body.size()) + "\r\n"
                  + "Connection: close\r\n\r\n" + body);
    socket->disconnectFromHost();
}
