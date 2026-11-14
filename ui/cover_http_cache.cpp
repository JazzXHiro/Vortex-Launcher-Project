#include "cover_http_cache.h"
#include "app_paths.h"

#include <QCoreApplication>
#include <QNetworkAccessManager>
#include <QNetworkDiskCache>
#include <QNetworkRequest>
#include <QThread>

#include <atomic>

namespace {

// Covers are large, rarely change and come from CDNs that mostly mark them
// cacheable for days. Up to about a thousand of them.
constexpr qint64 kCacheBytes = 200LL * 1024 * 1024;

// Set while a manager owns the cache directory. QNetworkDiskCache assumes it
// is the only one in its directory, so a second manager goes without.
std::atomic_bool g_cacheTaken{false};

// Reads a cover from disk whenever one is there, stale or not, rather than
// asking the CDN first. The default (PreferNetwork) revalidates an expired
// entry, and a round trip to answer 304 is most of the wait this is meant to
// remove. A cover that is replaced upstream keeps its old bytes until the
// cache evicts it -- which, for cover art, is the right trade.
class CachingNetworkAccessManager : public QNetworkAccessManager {
public:
    using QNetworkAccessManager::QNetworkAccessManager;

protected:
    QNetworkReply *createRequest(Operation op, const QNetworkRequest &request,
                                 QIODevice *outgoingData) override {
        if (op != GetOperation)
            return QNetworkAccessManager::createRequest(op, request, outgoingData);

        QNetworkRequest cached(request);
        cached.setAttribute(QNetworkRequest::CacheLoadControlAttribute,
                            QNetworkRequest::PreferCache);
        return QNetworkAccessManager::createRequest(op, cached, outgoingData);
    }
};

}  // namespace

// Called once per thread that loads over the network. Images load on Qt's
// pixmap reader thread, never the main one; the main thread's manager is
// what an XMLHttpRequest would use, and an API answer served stale from a
// PreferCache cache would be wrong, so it is left as QML's default.
QNetworkAccessManager *CoverHttpCacheFactory::create(QObject *parent) {
    if (QThread::currentThread() == QCoreApplication::instance()->thread())
        return new QNetworkAccessManager(parent);

    bool expected = false;
    if (!g_cacheTaken.compare_exchange_strong(expected, true))
        return new QNetworkAccessManager(parent);

    auto *manager = new CachingNetworkAccessManager(parent);
    auto *cache = new QNetworkDiskCache(manager);
    cache->setCacheDirectory(
        QString::fromStdWString(app_data_path("cover_http_cache").wstring()));
    cache->setMaximumCacheSize(kCacheBytes);
    manager->setCache(cache);

    QObject::connect(manager, &QObject::destroyed, [] { g_cacheTaken = false; });
    return manager;
}
