#pragma once

#include <QQmlNetworkAccessManagerFactory>

// Gives QML's image loader an HTTP disk cache.
//
// Every remote cover -- Wishlist, Recommendations, Browse, a not-installed
// Steam game's library art -- is an Image with an https source, and QML's
// default network manager has no cache at all. A card scrolled out of a grid
// lets go of its pixmap, Qt's own pixmap cache keeps only a couple of MB of
// those, and so scrolling back up downloaded the cover again: the blank
// "NOT IN LIBRARY" card for as long as the CDN took.
//
// With this installed the bytes come off disk instead, and keep doing so
// across restarts. The decode still happens; the download does not.
class CoverHttpCacheFactory : public QQmlNetworkAccessManagerFactory {
public:
    QNetworkAccessManager *create(QObject *parent) override;
};
