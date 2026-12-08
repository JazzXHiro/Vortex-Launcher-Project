#include "cover_thumb_provider.h"
#include "app_paths.h"
#include "vortex_log.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QMutex>
#include <QQuickWindow>
#include <QSaveFile>
#include <QThread>
#include <QThreadStorage>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <climits>
#include <memory>

namespace {

// A thumbnail not read for this long is deleted at startup, and the folder is
// trimmed, oldest first, once it passes the cap. At ~40 KB a cover the cap is
// several thousand games' worth.
constexpr qint64 kUnusedDays = 60;
constexpr qint64 kCapBytes = 256LL * 1024 * 1024;
constexpr qint64 kTrimToBytes = 200LL * 1024 * 1024;

constexpr int kDownloadTimeoutMs = 20000;
constexpr int kJpegQuality = 90;

QString thumbDir() {
    static const QString dir = [] {
        const QString path =
            QString::fromStdWString(app_data_path("cover_thumbs").wstring());
        QDir().mkpath(path);
        return path;
    }();
    return dir;
}

struct Source {
    QString localPath;   // set for file:// covers
    QUrl remote;         // set for http(s) covers
    bool isLocal() const { return !localPath.isEmpty(); }
    bool isValid() const { return isLocal() || remote.isValid(); }
};

// QML hands over encodeURIComponent(url). Whether or not the pixmap loader
// already undid one layer of that, a single fromPercentEncoding() lands on the
// original URL: the encoded form has no literal ':' or '/', so an id that still
// contains "://" was decoded already and is left alone.
Source parseId(const QString &id) {
    const QString text = id.contains(QLatin1String("://"))
                             ? id
                             : QUrl::fromPercentEncoding(id.toUtf8());
    const QUrl url(text);
    Source source;
    if (url.isLocalFile())
        source.localPath = url.toLocalFile();
    else if (url.scheme() == QLatin1String("http") || url.scheme() == QLatin1String("https"))
        source.remote = url;
    return source;
}

// One cover, whatever size it is asked for at: what takeFresh() goes by.
QString freshKey(const Source &source) {
    return source.isLocal() ? QStringLiteral("f|") + source.localPath
                            : QStringLiteral("u|") + QString::fromLatin1(source.remote.toEncoded());
}

// Path of the thumbnail for this source at this size; empty when a local
// source is missing. A local key includes the file's mtime and size, so art
// replaced on disk gets a thumbnail of its own rather than the old one.
QString thumbPathFor(const Source &source, const QSize &size) {
    QByteArray material;
    if (source.isLocal()) {
        const QFileInfo info(source.localPath);
        if (!info.exists())
            return {};
        material = "f|" + source.localPath.toUtf8() + '|'
                   + QByteArray::number(info.lastModified().toMSecsSinceEpoch()) + '|'
                   + QByteArray::number(info.size());
    } else {
        material = "u|" + source.remote.toEncoded();
    }
    material += '|' + QByteArray::number(size.width()) + 'x' + QByteArray::number(size.height());
    const QByteArray hash = QCryptographicHash::hash(material, QCryptographicHash::Sha1).toHex();
    return thumbDir() + QLatin1Char('/') + QString::fromLatin1(hash);
}

// The size to keep: covering the requested box (Image's PreserveAspectCrop
// does the cropping), and never larger than the original.
QSize targetSize(const QSize &original, const QSize &requested) {
    if (original.isEmpty())
        return original;
    QSize target;
    if (requested.width() > 0 && requested.height() > 0)
        target = original.scaled(requested, Qt::KeepAspectRatioByExpanding);
    else if (requested.width() > 0)
        target = QSize(requested.width(),
                       qMax(1, qRound(original.height() * double(requested.width()) / original.width())));
    else if (requested.height() > 0)
        target = QSize(qMax(1, qRound(original.width() * double(requested.height()) / original.height())),
                       requested.height());
    else
        return original;
    if (target.width() >= original.width() || target.height() >= original.height())
        return original;
    return target;
}

QImage decode(QImageReader &reader, const QSize &requested, QString *error) {
    const QSize original = reader.size();
    const QSize target = targetSize(original, requested);
    if (target.isValid() && target != original)
        reader.setScaledSize(target);
    QImage image = reader.read();
    if (image.isNull() && error)
        *error = reader.errorString();
    return image;
}

bool hasTransparency(const QImage &image) {
    if (!image.hasAlphaChannel())
        return false;
    const QImage argb = image.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < argb.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(argb.constScanLine(y));
        for (int x = 0; x < argb.width(); ++x)
            if (qAlpha(line[x]) != 255)
                return true;
    }
    return false;
}

void writeThumb(const QString &path, const QImage &image) {
    const bool alpha = hasTransparency(image);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return;
    QImageWriter writer(&file, alpha ? "png" : "jpg");
    bool ok;
    if (alpha) {
        ok = writer.write(image);
    } else {
        writer.setQuality(kJpegQuality);
        ok = writer.write(image.convertToFormat(QImage::Format_RGB32));
    }
    if (ok)
        file.commit();
    else
        file.cancelWriting();
}

// The thumbnail, if there is a good one. Refreshes its mtime at most once a
// day, which is what the housekeeping goes by.
QImage readThumb(const QString &path) {
    const QFileInfo info(path);
    if (!info.exists())
        return {};
    QImageReader reader(path);
    reader.setDecideFormatFromContent(true);
    QImage image = reader.read();
    if (image.isNull()) {
        QFile::remove(path);   // half-written or corrupt: make it again
        return {};
    }
    const QDateTime now = QDateTime::currentDateTime();
    if (info.lastModified().daysTo(now) >= 1) {
        QFile file(path);
        if (file.open(QIODevice::ReadWrite | QIODevice::ExistingOnly))
            file.setFileTime(now, QFileDevice::FileModificationTime);
    }
    return image;
}

// Blocking GET on the calling pool thread, which keeps a manager of its own so
// connections to the CDN are reused. Gives up early once `stop` is set.
QByteArray download(const QUrl &url, const std::atomic_bool &stop, QString *error) {
    static QThreadStorage<QNetworkAccessManager *> managers;
    if (!managers.hasLocalData())
        managers.setLocalData(new QNetworkAccessManager);
    QNetworkAccessManager *manager = managers.localData();

    QNetworkRequest request(url);
    request.setTransferTimeout(kDownloadTimeoutMs);
    std::unique_ptr<QNetworkReply> reply(manager->get(request));

    QEventLoop loop;
    QObject::connect(reply.get(), &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QTimer poll;
    poll.setInterval(100);
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
        if (stop)
            reply->abort();
    });
    poll.start();
    if (!reply->isFinished())
        loop.exec();

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (reply->error() != QNetworkReply::NoError || status >= 400) {
        if (error)
            *error = reply->errorString();
        return {};
    }
    return reply->readAll();
}

// Makes the thumbnail for a source that has none: decode (or download, then
// decode), scale, write it. Returns the scaled image.
QImage produce(const Source &source, const QSize &requested, const QString &thumbPath,
               const std::atomic_bool &stop, QString *error) {
    QImage image;
    if (source.isLocal()) {
        QImageReader reader(source.localPath);
        image = decode(reader, requested, error);
    } else {
        QByteArray bytes = download(source.remote, stop, error);
        if (bytes.isEmpty())
            return {};
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::ReadOnly);
        QImageReader reader(&buffer);
        image = decode(reader, requested, error);
    }
    if (!image.isNull() && !thumbPath.isEmpty())
        writeThumb(thumbPath, image);
    return image;
}

void housekeep() {
    QDir dir(thumbDir());
    QFileInfoList files = dir.entryInfoList(QDir::Files);
    const QDateTime now = QDateTime::currentDateTime();
    qint64 total = 0;
    QFileInfoList kept;
    for (const QFileInfo &info : files) {
        if (info.lastModified().daysTo(now) > kUnusedDays) {
            QFile::remove(info.absoluteFilePath());
            continue;
        }
        total += info.size();
        kept.append(info);
    }
    if (total <= kCapBytes)
        return;
    std::sort(kept.begin(), kept.end(), [](const QFileInfo &a, const QFileInfo &b) {
        return a.lastModified() < b.lastModified();
    });
    for (const QFileInfo &info : kept) {
        if (total <= kTrimToBytes)
            break;
        if (QFile::remove(info.absoluteFilePath()))
            total -= info.size();
    }
}

// Holds a cover only until the scene graph has made a texture of it, then
// lets the pixels go: Qt's default factory keeps every decoded cover in RAM
// for as long as its card lives, a second copy of what is already on the GPU
// (288x432x4, about half a megabyte a card). Should the texture ever have to
// be made again -- the scene graph reset, the window hidden and shown -- or
// someone asks for the pixels, they are read back from the thumbnail, which
// takes a millisecond or two. A cover with no thumbnail on disk (the write
// failed) keeps its pixels, since there would be nothing to read back.
class ThumbTextureFactory : public QQuickTextureFactory {
public:
    ThumbTextureFactory(const QImage &image, const QString &thumbPath)
        : m_image(image),
          m_thumbPath(thumbPath),
          m_size(image.size()),
          m_bytes(int(qMin<qsizetype>(image.sizeInBytes(), INT_MAX))),
          m_reloadable(!thumbPath.isEmpty() && QFileInfo::exists(thumbPath)) {}

    QSGTexture *createTexture(QQuickWindow *window) const override {
        QImage image;
        {
            QMutexLocker lock(&m_mutex);
            image = m_image.isNull() ? reload() : m_image;
            if (m_reloadable)
                m_image = QImage();
        }
        if (image.isNull())
            return nullptr;
        return window->createTextureFromImage(image, QQuickWindow::TextureCanUseAtlas);
    }

    QSize textureSize() const override { return m_size; }
    int textureByteCount() const override { return m_bytes; }

    QImage image() const override {
        QMutexLocker lock(&m_mutex);
        return m_image.isNull() ? reload() : m_image;
    }

private:
    QImage reload() const {
        QImageReader reader(m_thumbPath);
        reader.setDecideFormatFromContent(true);
        return reader.read();
    }

    mutable QMutex m_mutex;
    mutable QImage m_image;
    const QString m_thumbPath;
    const QSize m_size;
    const int m_bytes;
    const bool m_reloadable;
};

class ThumbResponse : public QQuickImageResponse {
public:
    QQuickTextureFactory *textureFactory() const override {
        return new ThumbTextureFactory(m_image, m_thumbPath);
    }
    QString errorString() const override { return m_error; }
    void cancel() override { m_cancelled = true; }

    bool cancelled() const { return m_cancelled; }

    // The last thing any job does with this response: once finished() is out,
    // the engine may delete it.
    void finish(const QImage &image, const QString &error, const QString &thumbPath = {}) {
        m_image = image;
        m_thumbPath = thumbPath;
        m_error = image.isNull() && error.isEmpty()
                      ? QStringLiteral("Cover could not be loaded")
                      : error;
        emit finished();
    }

private:
    std::atomic_bool m_cancelled{false};
    QImage m_image;
    QString m_thumbPath;
    QString m_error;
};

}  // namespace

CoverThumbProvider::CoverThumbProvider() {
    m_decodePool.setMaxThreadCount(qBound(2, QThread::idealThreadCount() / 2, 4));
    // Remote misses wait on the network, so they get threads of their own
    // rather than holding up thumbnail reads. A minute's grace keeps each
    // thread's manager, and its connection to the CDN, across a scroll; after
    // that the idle threads go, and QThreadStorage deletes their managers.
    m_netPool.setMaxThreadCount(4);
    m_netPool.setExpiryTimeout(60000);
    m_backgroundPool.setMaxThreadCount(1);
    m_backgroundPool.setThreadPriority(QThread::LowestPriority);

    m_backgroundPool.start([] { housekeep(); });
}

CoverThumbProvider::~CoverThumbProvider() {
    m_shuttingDown = true;
    ++m_prewarmGeneration;
    m_backgroundPool.waitForDone();
    m_netPool.waitForDone();
    m_decodePool.waitForDone();
}

QQuickImageResponse *CoverThumbProvider::requestImageResponse(const QString &id,
                                                              const QSize &requestedSize) {
    static std::atomic_bool logged{false};
    if (!logged.exchange(true))
        vlog::line("Covers", "Thumbnail size " + std::to_string(requestedSize.width()) + "x"
                                 + std::to_string(requestedSize.height()));

    auto *response = new ThumbResponse;
    m_decodePool.start([this, response, id, requestedSize] {
        if (response->cancelled() || m_shuttingDown) {
            response->finish({}, QStringLiteral("Cancelled"));
            return;
        }
        const Source source = parseId(id);
        if (!source.isValid()) {
            response->finish({}, QStringLiteral("Unsupported cover URL"));
            return;
        }
        const QString thumbPath = thumbPathFor(source, requestedSize);
        if (thumbPath.isEmpty()) {
            response->finish({}, QStringLiteral("Cover file not found"));
            return;
        }

        QImage image = readThumb(thumbPath);
        if (!image.isNull()) {
            response->finish(image, {}, thumbPath);
            return;
        }

        if (source.isLocal()) {
            QString error;
            image = produce(source, requestedSize, thumbPath, m_shuttingDown, &error);
            // Before finished(), so the card asking at Ready already sees it.
            if (!image.isNull())
                markFresh(freshKey(source));
            response->finish(image, error, thumbPath);
            return;
        }

        // Remote and not thumbnailed yet: off to the network pool. This job
        // touches the response no further.
        m_netPool.start([this, response, source, requestedSize, thumbPath] {
            if (m_shuttingDown) {
                response->finish({}, QStringLiteral("Cancelled"));
                return;
            }
            QString error;
            const QImage fetched =
                produce(source, requestedSize, thumbPath, m_shuttingDown, &error);
            if (!fetched.isNull())
                markFresh(freshKey(source));
            response->finish(fetched, error, thumbPath);
        });
    });
    return response;
}

void CoverThumbProvider::prewarm(const QStringList &urls, int width, int height) {
    if (urls.isEmpty() || width <= 0 || height <= 0)
        return;
    const int generation = ++m_prewarmGeneration;
    const QSize size(width, height);
    m_backgroundPool.start([this, urls, size, generation] {
        int made = 0;
        for (const QString &url : urls) {
            if (m_shuttingDown || m_prewarmGeneration != generation)
                return;
            if (url.isEmpty())
                continue;
            // Same id QML would hand over, so the same thumbnail.
            const Source source = parseId(QString::fromUtf8(QUrl::toPercentEncoding(url)));
            if (!source.isValid())
                continue;
            const QString thumbPath = thumbPathFor(source, size);
            if (thumbPath.isEmpty() || QFileInfo::exists(thumbPath))
                continue;
            QString error;
            // Made ahead of being shown: its first appearance still fades in.
            if (!produce(source, size, thumbPath, m_shuttingDown, &error).isNull()) {
                markFresh(freshKey(source));
                ++made;
            }
        }
        if (made > 0)
            vlog::line("Covers", "Prewarmed " + std::to_string(made) + " thumbnails");
    });
}

void CoverThumbProvider::markFresh(const QString &key) {
    QMutexLocker lock(&m_freshMutex);
    m_fresh.insert(key);
}

bool CoverThumbProvider::takeFresh(const QString &source) {
    static const QString prefix = QStringLiteral("image://coverthumb/");
    if (!source.startsWith(prefix))
        return false;
    const Source parsed = parseId(source.mid(prefix.size()));
    if (!parsed.isValid())
        return false;
    QMutexLocker lock(&m_freshMutex);
    return m_fresh.remove(freshKey(parsed));
}
