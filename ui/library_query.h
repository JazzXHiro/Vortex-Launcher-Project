#ifndef LIBRARY_QUERY_H
#define LIBRARY_QUERY_H

#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

// The Library tab's sorting and filtering (FilterPanel.qml), on plain records
// so it can be tested without the launcher (tests/library_query_test.cpp).
// vortex_bridge_library.cpp builds the records from the library's rows.

struct LibraryEntry {
    QString     name;
    QString     source;        // the row's own: "Steam", "Local", "PS2", ...
    QString     platform;      // libraryPlatform()
    QString     library;       // libraryOrigin()
    QStringList genres;
    QStringList modes;         // as IGDB spells them
    // 0 on any of these means there is no value: unrated, never played, ...
    double      rating        = 0.0;
    int         releaseYear   = 0;
    qint64      playtime      = 0;
    qint64      size          = -1;   // -1: not measured, or not installed
    qint64      timeToBeat    = 0;
    qint64      dateAdded     = 0;
    qint64      lastPlayed    = 0;
    bool        installed = true;
    bool        favorite  = false;
    bool        played    = false;
    bool        finished  = false;
};

struct LibraryFilter {
    // "name", "rating", "releaseYear", "timePlayed", "size", "timeToBeat",
    // "dateAdded" or "lastPlayed"; "none" keeps the order the entries came in.
    QString       sortBy = QStringLiteral("name");
    bool          descending = false;
    // Within one set a game fits any of the values; across sets it has to fit
    // every set that holds something.
    QSet<QString> status;      // "installed", "notInstalled", "favorite", "played", "finished"
    QSet<QString> modes, genres, platforms, libraries;
    int           yearFrom = 0, yearTo = 0;   // 0: open at that end

    static LibraryFilter fromMap(const QVariantMap &map);
};

struct LibraryFacets {
    QStringList genres, modes, platforms, libraries;
    int         yearMin = 0, yearMax = 0;     // 0 when no game has a year
};

// The machine a row's game runs on: "PC" for the stores and local games, the
// console otherwise, which is what those rows' source already names.
QString libraryPlatform(const QString &source);

// Where a row's game comes from: the store that installs it, "Emulated" for a
// console game, "Others" for a PC game no store is known for.
QString libraryOrigin(const QString &source, bool isEa, bool isRiot);

bool libraryMatches(const LibraryEntry &entry, const LibraryFilter &filter);

// Positions of the entries that match, in the order asked for. An entry with
// no value for the sort goes last in either direction; ties go by name.
// Unsorted, they stay in the order given and `descending` means nothing.
QVector<int> libraryOrder(const QVector<LibraryEntry> &entries, const LibraryFilter &filter);

LibraryFacets libraryFacets(const QVector<LibraryEntry> &entries);

#endif // LIBRARY_QUERY_H
