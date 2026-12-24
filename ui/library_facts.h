#ifndef LIBRARY_FACTS_H
#define LIBRARY_FACTS_H

#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>

#include <filesystem>
#include <mutex>
#include <utility>
#include <vector>

// Two things about a library game that nothing else on the machine records:
// when it came into the library, and how much room its files take. Kept in
// library_added.json and install_sizes.json beside the launcher.
//
// Used from the scan thread and the size walk as well as the UI thread, so
// every call takes the lock.
class LibraryFacts {
public:
    explicit LibraryFacts(const std::filesystem::path &baseDir);

    // One game, however it is listed: the store's own id for Steam and Epic,
    // so a game keeps its date when it is installed, moved or uninstalled;
    // the path for everything else.
    static QString steamKey(int appid);
    static QString epicKey(const QString &appName);
    static QString pathKey(const QString &installDir);

    // What a scan found: key and install path. A game not seen before is dated
    // now. The first time ever, when all of them are only new to this record,
    // each gets the date its folder or ROM file was created on this disk, or
    // the date of the folder it is in when that is later.
    void recordInstalled(const std::vector<std::pair<QString, QString>> &games);

    // The same for a store's list of owned games, installed or not. `list`
    // names the list (a store and an account). The games on it the first time
    // it is seen were bought on dates nothing here knows, so they get none.
    void recordOwned(const QString &list, const QStringList &keys);

    // Seconds since the epoch, 0 when it is not known.
    qint64 dateAdded(const QString &key) const;

    // Bytes, -1 when the folder has not been measured.
    qint64 installSize(const QString &installDir) const;
    // Whether there is no measurement younger than maxAgeSeconds.
    bool   sizeIsStale(const QString &installDir, qint64 maxAgeSeconds) const;
    void   setInstallSize(const QString &installDir, qint64 bytes);
    void   forgetInstallSize(const QString &installDir);

private:
    struct Size { qint64 bytes = -1; qint64 at = 0; };

    void saveDates() const;
    void saveSizes() const;

    mutable std::mutex     m_mutex;
    QString                m_datesPath, m_sizesPath;
    bool                   m_installedSeen = false;
    QSet<QString>          m_listsSeen;
    // 0: on an owned list when it was first seen, so dated once it is
    // installed. -1: installed at the start with no date to be had.
    QHash<QString, qint64> m_added;
    QHash<QString, Size>   m_sizes;
};

#endif // LIBRARY_FACTS_H
