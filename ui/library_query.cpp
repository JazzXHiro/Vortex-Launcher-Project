#include "library_query.h"

#include <QCollator>

#include <algorithm>
#include <optional>

namespace {

bool isPcSource(const QString &source) {
    return source == QLatin1String("Steam") || source == QLatin1String("Epic")
        || source == QLatin1String("Local");
}

QSet<QString> setOf(const QVariant &value) {
    const QStringList list = value.toStringList();
    return QSet<QString>(list.begin(), list.end());
}

bool anyOf(const QStringList &values, const QSet<QString> &wanted) {
    return std::any_of(values.begin(), values.end(),
                       [&](const QString &value) { return wanted.contains(value); });
}

QCollator nameCollator() {
    QCollator collator;
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    collator.setNumericMode(true);      // "Portal 2" before "Portal 10"
    return collator;
}

// The figure a sort goes by, nothing when the game has none.
std::optional<double> sortValue(const LibraryEntry &e, const QString &by) {
    const auto positive = [](double value) {
        return value > 0 ? std::optional<double>(value) : std::nullopt;
    };
    if (by == QLatin1String("rating"))      return positive(e.rating);
    if (by == QLatin1String("releaseYear")) return positive(e.releaseYear);
    if (by == QLatin1String("timePlayed"))  return positive(double(e.playtime));
    if (by == QLatin1String("timeToBeat"))  return positive(double(e.timeToBeat));
    if (by == QLatin1String("dateAdded"))   return positive(double(e.dateAdded));
    if (by == QLatin1String("lastPlayed"))  return positive(double(e.lastPlayed));
    if (by == QLatin1String("size"))
        return e.installed && e.size >= 0 ? std::optional<double>(double(e.size)) : std::nullopt;
    return std::nullopt;
}

} // namespace

LibraryFilter LibraryFilter::fromMap(const QVariantMap &map) {
    LibraryFilter filter;
    if (map.contains(QStringLiteral("sortBy")))
        filter.sortBy = map.value(QStringLiteral("sortBy")).toString();
    filter.descending = map.value(QStringLiteral("descending")).toBool();
    filter.status     = setOf(map.value(QStringLiteral("status")));
    filter.modes      = setOf(map.value(QStringLiteral("modes")));
    filter.genres     = setOf(map.value(QStringLiteral("genres")));
    filter.platforms  = setOf(map.value(QStringLiteral("platforms")));
    filter.libraries  = setOf(map.value(QStringLiteral("libraries")));
    filter.yearFrom   = map.value(QStringLiteral("yearFrom")).toInt();
    filter.yearTo     = map.value(QStringLiteral("yearTo")).toInt();
    return filter;
}

QString libraryPlatform(const QString &source) {
    return isPcSource(source) ? QStringLiteral("PC") : source;
}

QString libraryOrigin(const QString &source, bool isEa, bool isRiot) {
    if (source == QLatin1String("Steam") || source == QLatin1String("Epic"))
        return source;
    if (!isPcSource(source))
        return QStringLiteral("Emulated");
    return isEa ? QStringLiteral("EA") : isRiot ? QStringLiteral("Riot") : QStringLiteral("Others");
}

bool libraryMatches(const LibraryEntry &e, const LibraryFilter &f) {
    if (!f.status.isEmpty()
        && !(e.installed  && f.status.contains(QStringLiteral("installed")))
        && !(!e.installed && f.status.contains(QStringLiteral("notInstalled")))
        && !(e.favorite   && f.status.contains(QStringLiteral("favorite")))
        && !(e.played     && f.status.contains(QStringLiteral("played")))
        && !(e.finished   && f.status.contains(QStringLiteral("finished"))))
        return false;
    if (!f.modes.isEmpty() && !anyOf(e.modes, f.modes))
        return false;
    if (!f.genres.isEmpty() && !anyOf(e.genres, f.genres))
        return false;
    if (!f.platforms.isEmpty() && !f.platforms.contains(e.platform))
        return false;
    if (!f.libraries.isEmpty() && !f.libraries.contains(e.library))
        return false;
    // A game with no known year is in no span of years.
    if ((f.yearFrom > 0 || f.yearTo > 0) && e.releaseYear <= 0)
        return false;
    if (f.yearFrom > 0 && e.releaseYear < f.yearFrom)
        return false;
    if (f.yearTo > 0 && e.releaseYear > f.yearTo)
        return false;
    return true;
}

QVector<int> libraryOrder(const QVector<LibraryEntry> &entries, const LibraryFilter &filter) {
    QVector<int> order;
    if (filter.sortBy == QLatin1String("none")) {
        for (int i = 0; i < entries.size(); ++i)
            if (libraryMatches(entries[i], filter))
                order << i;
        return order;
    }

    struct Item {
        int                   index;
        std::optional<double> value;
        QCollatorSortKey      name;
    };
    const QCollator collator = nameCollator();
    std::vector<Item> items;
    items.reserve(entries.size());
    for (int i = 0; i < entries.size(); ++i)
        if (libraryMatches(entries[i], filter))
            items.push_back({ i, sortValue(entries[i], filter.sortBy),
                              collator.sortKey(entries[i].name) });

    const bool byName = filter.sortBy == QLatin1String("name");
    std::stable_sort(items.begin(), items.end(), [&](const Item &a, const Item &b) {
        const int names = a.name.compare(b.name);
        if (byName)
            return filter.descending ? names > 0 : names < 0;
        if (a.value.has_value() != b.value.has_value())
            return a.value.has_value();
        if (a.value && *a.value != *b.value)
            return filter.descending ? *a.value > *b.value : *a.value < *b.value;
        return names < 0;
    });

    order.reserve(int(items.size()));
    for (const Item &item : items)
        order << item.index;
    return order;
}

LibraryFacets libraryFacets(const QVector<LibraryEntry> &entries) {
    QSet<QString> genres, modes, platforms, libraries;
    LibraryFacets facets;
    for (const LibraryEntry &e : entries) {
        for (const QString &genre : e.genres) genres.insert(genre);
        for (const QString &mode : e.modes)   modes.insert(mode);
        platforms.insert(e.platform);
        libraries.insert(e.library);
        if (e.releaseYear > 0) {
            facets.yearMin = facets.yearMin == 0 ? e.releaseYear
                                                 : std::min(facets.yearMin, e.releaseYear);
            facets.yearMax = std::max(facets.yearMax, e.releaseYear);
        }
    }

    const QCollator collator = nameCollator();
    // The ones named come first or last, in the order given; the rest by name.
    const auto ordered = [&](const QSet<QString> &found, const QStringList &first,
                             const QStringList &last) {
        QStringList middle, out;
        for (const QString &value : found)
            if (!first.contains(value) && !last.contains(value))
                middle << value;
        std::sort(middle.begin(), middle.end(), collator);
        for (const QString &value : first)
            if (found.contains(value)) out << value;
        out << middle;
        for (const QString &value : last)
            if (found.contains(value)) out << value;
        return out;
    };
    facets.genres    = ordered(genres, {}, {});
    facets.modes     = ordered(modes, {}, {});
    facets.platforms = ordered(platforms, { QStringLiteral("PC") }, {});
    facets.libraries = ordered(libraries, { QStringLiteral("Steam"), QStringLiteral("Epic") },
                               { QStringLiteral("Emulated"), QStringLiteral("Others") });
    return facets;
}
