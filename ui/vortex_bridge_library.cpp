// VortexBridge's half of the Library tab's filter panel (FilterPanel.qml): the
// rows in the order and selection it asks for, and the figures it sorts and
// filters by that the scan does not collect -- install sizes measured in the
// background, dates added, and IGDB's facts about games that are owned but not
// installed. The sorting and matching itself is library_query.cpp.

#include "vortex_bridge.h"

#include "game_manager.h"
#include "igdb_manager.h"
#include "library_facts.h"
#include "library_query.h"
#include "metadata_manager.h"
#include "preference_manager.h"
#include "sega_disc.h"
#include "vortex_log.h"

#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QThread>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

// From vortex_bridge.cpp.
void applyGameMetadata(QVariantMap &game, long long igdbId);
std::string apicalypseQuoted(const QString &text);
QString igdbSlug(const QString &text);

namespace {

// A measured size is taken as current for a day. The details page measures
// again whenever it opens, so a game that just updated is right there at once.
constexpr qint64 kSizeFreshSeconds = 24 * 60 * 60;
// A game IGDB had no answer for is asked about again after this long.
constexpr qint64 kUnmatchedRetrySeconds = 30LL * 24 * 60 * 60;
constexpr qint64 kRatingRefreshSeconds  = 7LL * 24 * 60 * 60;
constexpr qint64 kPcPlatform = 6;
constexpr int    kEpicSource = 26;
constexpr int    kPortType   = 11;
// IGDB allows four requests a second, and a details page may want one too.
constexpr int    kIgdbPauseMs = 300;

// The key a game's date added is filed under (library_facts.h).
QString addedKey(const BridgeGame &game) {
    if (game.source == "Steam" && game.appid > 0)
        return LibraryFacts::steamKey(game.appid);
    if (game.source == "Epic" && !game.epicAppName.empty())
        return LibraryFacts::epicKey(QString::fromStdString(game.epicAppName));
    return LibraryFacts::pathKey(QString::fromStdString(game.installDir.string()));
}

// The sum of the files' sizes, as Explorer's "Size" reports it; -1 when the
// path is gone. Symlinks and junctions are not followed (the iterator's
// default), so a folder linking back up the tree cannot loop, and nothing
// outside the install is counted. Folders it may not read are skipped rather
// than failing the whole walk.
qint64 measureInstall(const fs::path &root, const std::atomic_bool &stop) {
    std::error_code ec;
    qint64 total = -1;
    // An emulated game's ROM: with its tracks when it is only the sheet
    // that lists them (.cue, .gdi, .m3u).
    if (fs::is_regular_file(root, ec)) {
        for (const fs::path &file : disc_files(root)) {
            const auto size = fs::file_size(file, ec);
            if (!ec)
                total = std::max<qint64>(total, 0) + static_cast<qint64>(size);
        }
    } else if (fs::is_directory(root, ec)) {
        total = 0;
        fs::recursive_directory_iterator it(
            root, fs::directory_options::skip_permission_denied, ec);
        const fs::recursive_directory_iterator end;
        while (!ec && it != end) {
            if (stop)
                return -1;
            std::error_code fileEc;
            if (it->is_regular_file(fileEc)) {
                const auto size = it->file_size(fileEc);
                if (!fileEc)
                    total += static_cast<qint64>(size);
            }
            // skip_permission_denied already steps past locked folders; any
            // other failure leaves the iterator unusable, so keep what was
            // counted rather than report nothing.
            it.increment(ec);
        }
    }
    return total;
}

QStringList splitLabels(const QString &joined) {
    if (joined.isEmpty() || joined == QLatin1String("Unknown"))
        return {};
    return joined.split(QStringLiteral(", "), Qt::SkipEmptyParts);
}

QString canonical(const QString &name) {
    return QString::fromStdString(make_canonical(name.toStdString()));
}

QString idList(const QList<qint64> &ids, int start, int count) {
    QStringList out;
    for (int i = start; i < std::min<int>(start + count, int(ids.size())); ++i)
        out << QString::number(ids.at(i));
    return out.join(',');
}

QJsonArray askIgdb(const char *endpoint, const std::string &body) {
    QThread::msleep(kIgdbPauseMs);
    const QJsonDocument answer =
        QJsonDocument::fromJson(QByteArray::fromStdString(igdb_query(endpoint, body)));
    if (!answer.isArray())
        throw std::runtime_error("IGDB's answer is not a list");
    return answer.array();
}

std::vector<std::string> namesIn(const QJsonValue &list) {
    std::vector<std::string> names;
    for (const QJsonValue &entry : list.toArray()) {
        const QString name = entry.toObject().value("name").toString();
        if (!name.isEmpty())
            names.push_back(name.toStdString());
    }
    return names;
}

// What ratingOf() reads.
#define IGDB_RATING_FIELDS                                                          \
    "total_rating,game_type,parent_game.total_rating,parent_game.game_type,"        \
    "parent_game.parent_game.total_rating"

// A game's rating, 0 with none. IGDB files a console's port of a game on its
// own and often nobody has rated that one; it has the rating of the game it is
// a port of then, or of the one that is a port of in turn.
double ratingOf(QJsonObject game) {
    double rating = game.value("total_rating").toDouble();
    while (rating <= 0 && game.value("game_type").toInt() == kPortType
           && game.value("parent_game").isObject()) {
        game = game.value("parent_game").toObject();
        rating = game.value("total_rating").toDouble();
    }
    return rating;
}

// One /games answer as igdb_manager.cpp files it.
GameMetadata metadataFrom(const QJsonObject &game, qint64 timeToBeat) {
    GameMetadata meta;
    meta.igdb_id = game.value("id").toInteger();
    meta.rating  = ratingOf(game);
    meta.rating_checked = QDateTime::currentSecsSinceEpoch();
    meta.time_to_beat_seconds = timeToBeat;
    meta.all_genres = namesIn(game.value("genres"));
    meta.themes     = namesIn(game.value("themes"));
    meta.game_modes = namesIn(game.value("game_modes"));
    meta.release_year = release_year_from_epoch(game.value("first_release_date").toInteger());
    for (const QJsonValue &entry : game.value("involved_companies").toArray()) {
        const QJsonObject company = entry.toObject();
        const QString name = company.value("company").toObject().value("name").toString();
        if (company.value("developer").toBool() && !name.isEmpty()) {
            meta.developer = name.toStdString();
            break;
        }
    }
    return meta;
}

// Which of IGDB's PC games with an Epic game's exact title it is, 0 when that
// cannot be told: two different games share the name, and a guess would put one
// game's facts on the other.
qint64 pickByTitle(QList<QJsonObject> found) {
    const auto keep = [&found](auto &&test) {
        QList<QJsonObject> kept;
        for (const QJsonObject &game : found)
            if (test(game))
                kept << game;
        if (!kept.isEmpty())
            found = kept;
    };
    const auto isMain = [](const QJsonObject &game) {
        return !game.contains("parent_game") && !game.contains("version_parent");
    };
    if (found.size() > 1)
        keep([](const QJsonObject &game) { return game.contains("first_release_date"); });
    if (found.size() > 1)
        keep(isMain);
    if (found.size() > 1)
        keep([](const QJsonObject &game) {
            for (const QJsonValue &link : game.value("external_games").toArray())
                if (link.toObject().value("external_game_source").toInt() == kEpicSource)
                    return true;
            return false;
        });
    return found.size() == 1 ? found.first().value("id").toInteger() : 0;
}

} // namespace

// ---- Set-up and shutdown ----------------------------------------------------

void VortexBridge::startLibraryFacts() {
    m_facts = std::make_shared<LibraryFacts>(m_baseDir);
    m_libraryStop = std::make_shared<std::atomic_bool>(false);

    m_libraryDataTimer = new QTimer(this);
    m_libraryDataTimer->setSingleShot(true);
    m_libraryDataTimer->setInterval(300);
    connect(m_libraryDataTimer, &QTimer::timeout, this, &VortexBridge::libraryDataChanged);
    // Everything that rewrites a row in place, or changes what one counts as.
    for (const auto signal : { &VortexBridge::artRevisionChanged, &VortexBridge::favoritesChanged,
                               &VortexBridge::playedGamesChanged, &VortexBridge::finishedChanged })
        connect(this, signal, this, &VortexBridge::noteLibraryDataChanged);

    m_metadataFillTimer = new QTimer(this);
    m_metadataFillTimer->setSingleShot(true);
    m_metadataFillTimer->setInterval(1000);
    connect(m_metadataFillTimer, &QTimer::timeout, this, &VortexBridge::startMetadataFill);

    QFile file(QString::fromStdWString((m_baseDir / "owned_igdb_ids.json").wstring()));
    if (file.open(QIODevice::ReadOnly)) {
        const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
        for (auto it = root.begin(); it != root.end(); ++it) {
            const QJsonObject entry = it.value().toObject();
            m_ownedIgdb.insert(it.key(), { entry.value("id").toInteger(),
                                           entry.value("at").toInteger() });
        }
    }
}

void VortexBridge::stopLibraryWork() {
    *m_libraryStop = true;
    if (m_sizeThread)
        m_sizeThread->wait(2000);
}

void VortexBridge::noteLibraryDataChanged() {
    // Not restarted while it runs, so a steady stream still gets through.
    if (!m_libraryDataTimer->isActive())
        m_libraryDataTimer->start();
}

// ---- Dates added ------------------------------------------------------------

void VortexBridge::recordInstalledGames(const std::vector<BridgeGame> &games) {
    std::vector<std::pair<QString, QString>> found;
    found.reserve(games.size());
    for (const BridgeGame &game : games)
        found.emplace_back(addedKey(game), QString::fromStdString(game.installDir.string()));
    m_facts->recordInstalled(found);
}

void VortexBridge::addLibraryFacts(QVariantMap &row, const BridgeGame &game) const {
    row["dateAdded"] = m_facts->dateAdded(addedKey(game));
    row["sizeBytes"] = m_facts->installSize(row.value("installDir").toString());
}

void VortexBridge::describeOwnedRow(QVariantMap &row) const {
    const int appid = row.value("appid").toInt();
    const QString key = appid > 0 ? LibraryFacts::steamKey(appid)
                                  : LibraryFacts::epicKey(row.value("epicAppName").toString());
    row["dateAdded"] = m_facts->dateAdded(key);
    const qint64 igdbId = m_ownedIgdb.value(key).id;
    if (igdbId > 0 && has_game_metadata(igdbId))
        applyGameMetadata(row, igdbId);
}

// ---- Install sizes ----------------------------------------------------------

void VortexBridge::applyInstallSize(const QString &installDir, qint64 bytes) {
    for (QVariant &entry : m_gameList) {
        QVariantMap row = entry.toMap();
        if (row.value("installDir").toString().compare(installDir, Qt::CaseInsensitive) != 0)
            continue;
        row["sizeBytes"] = bytes;
        entry = row;
    }
    invalidateGameIndex();
    noteLibraryDataChanged();
    emit installSizeReady(installDir, static_cast<double>(bytes));
}

// The details page's "on disk" figure. A walk of a 100 GB install touches tens
// of thousands of files and can take seconds on a cold HDD, so it runs on its
// own thread like every other blocking call.
double VortexBridge::requestInstallSize(QString installDir) {
    installDir = installDir.trimmed();
    if (installDir.isEmpty())
        return -1;

    const double cached = static_cast<double>(m_facts->installSize(installDir));
    const QString key = installDir.toLower();
    if (m_installSizesPending.contains(key))
        return cached;
    m_installSizesPending.insert(key);

    QThread *thread = QThread::create([this, installDir, key, facts = m_facts,
                                       stop = m_libraryStop]() {
        const qint64 total = measureInstall(fs::path(installDir.toStdWString()), *stop);
        if (*stop)
            return;
        if (total >= 0)
            facts->setInstallSize(installDir, total);
        else
            facts->forgetInstallSize(installDir);
        QMetaObject::invokeMethod(this, [this, installDir, key, total]() {
            m_installSizesPending.remove(key);
            applyInstallSize(installDir, total);
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start(QThread::LowPriority);
    return cached;
}

// Every installed game's size, for sorting: one folder after another on one
// thread in Windows' background mode, whose disk reads wait for everyone
// else's. Only what has no figure from the last day, never-measured first.
void VortexBridge::measureLibrarySizes() {
    if (m_sizeThread) {
        m_sizePassQueued = true;
        return;
    }
    QStringList unknown, stale;
    for (const BridgeGame &game : m_internalGames) {
        const QString dir = QString::fromStdString(game.installDir.string());
        if (dir.isEmpty() || !m_facts->sizeIsStale(dir, kSizeFreshSeconds))
            continue;
        (m_facts->installSize(dir) < 0 ? unknown : stale) << dir;
    }
    const QStringList wanted = unknown + stale;
    if (wanted.isEmpty())
        return;
    vlog::line("Sizes", "Measuring " + std::to_string(wanted.size()) + " installed games");

    m_sizeThread = QThread::create([this, wanted, facts = m_facts, stop = m_libraryStop]() {
#ifdef _WIN32
        SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);
#endif
        for (const QString &dir : wanted) {
            const qint64 total = measureInstall(fs::path(dir.toStdWString()), *stop);
            if (*stop)
                return;
            if (total < 0)
                continue;
            facts->setInstallSize(dir, total);
            QMetaObject::invokeMethod(this, [this, dir, total]() {
                applyInstallSize(dir, total);
            }, Qt::QueuedConnection);
        }
    });
    connect(m_sizeThread, &QThread::finished, this, [this]() {
        m_sizeThread->deleteLater();
        m_sizeThread = nullptr;
        if (*m_libraryStop)
            return;
        vlog::line("Sizes", "Install sizes are up to date");
        if (m_sizePassQueued) {
            m_sizePassQueued = false;
            measureLibrarySizes();
        }
    });
    m_sizeThread->start(QThread::LowestPriority);
}

// ---- IGDB's facts -----------------------------------------------------------

void VortexBridge::queueMetadataFill() {
    if (!m_metadataFillTimer->isActive())
        m_metadataFillTimer->start();
}

// Rows are patched where they lie, without gameListChanged, for the reason
// updateGameRow() gives.
void VortexBridge::applyFilledMetadata() {
    // A scan in progress has rows further along than m_internalGames is, and
    // builds each one from the cache itself.
    if (m_libraryResolved && m_gameList.size() == static_cast<int>(m_internalGames.size())) {
        for (int i = 0; i < m_gameList.size(); ++i) {
            QVariantMap row = m_gameList[i].toMap();
            applyGameMetadata(row, m_internalGames[i].igdb_id);
            m_gameList[i] = row;
        }
        invalidateGameIndex();
    }
    for (QVariantList *list : { &m_ownedSteamGames, &m_ownedEpicGames }) {
        for (QVariant &entry : *list) {
            QVariantMap row = entry.toMap();
            describeOwnedRow(row);
            entry = row;
        }
    }
    noteLibraryDataChanged();
}

void VortexBridge::saveOwnedIgdbIds() const {
    QJsonObject root;
    for (auto it = m_ownedIgdb.constBegin(); it != m_ownedIgdb.constEnd(); ++it)
        root[it.key()] = QJsonObject{ { "id", it->id }, { "at", it->at } };
    QSaveFile file(QString::fromStdWString((m_baseDir / "owned_igdb_ids.json").wstring()));
    if (!file.open(QIODevice::WriteOnly))
        return;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    file.commit();
}

// Asks IGDB for what the cache lacks: the release year of every game in it, its
// rating again once a week, since those move as people vote, and for owned games that are not installed, which game each one is and then
// its full record. Steam games are matched by IGDB's own link to their app id.
// IGDB has no usable link for Epic's ids, so those go by exact title on PC.
void VortexBridge::startMetadataFill() {
    // The scan writes the same cache and ends by calling here.
    if (!m_libraryResolved || m_isLoading)
        return;
    if (m_metadataFilling) {
        m_metadataFillQueued = true;
        return;
    }

    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const auto unasked = [&](const QString &key) {
        const auto it = m_ownedIgdb.constFind(key);
        return it == m_ownedIgdb.constEnd()
            || (it->id <= 0 && now - it->at > kUnmatchedRetrySeconds);
    };
    QList<qint64> steamIds, known;
    QList<QPair<QString, QString>> epicTitles;     // key, name
    if (m_showUninstalled) {
        for (const QVariant &entry : m_ownedSteamGames) {
            const int appid = entry.toMap().value("appid").toInt();
            if (unasked(LibraryFacts::steamKey(appid)))
                steamIds << appid;
            else
                known << m_ownedIgdb.value(LibraryFacts::steamKey(appid)).id;
        }
        for (const QVariant &entry : m_ownedEpicGames) {
            const QVariantMap row = entry.toMap();
            const QString key = LibraryFacts::epicKey(row.value("epicAppName").toString());
            if (unasked(key))
                epicTitles << qMakePair(key, row.value("name").toString());
            else
                known << m_ownedIgdb.value(key).id;
        }
    }
    for (const BridgeGame &game : m_internalGames)
        known << game.igdb_id;

    // Each id is asked about once a session: some have no record or no date.
    const auto firstTime = [this](qint64 id) {
        if (id <= 0 || m_metadataFillAsked.contains(id))
            return false;
        m_metadataFillAsked.insert(id);
        return true;
    };
    QList<qint64> records, years;
    for (const qint64 id : known)
        if (id > 0 && !has_game_metadata(id) && firstTime(id))
            records << id;
    for (const long long id : metadata_ids_without_release_year())
        if (firstTime(id))
            years << id;
    const std::vector<long long> ratings =
        metadata_ids_with_rating_before(now - kRatingRefreshSeconds);
    if (steamIds.isEmpty() && epicTitles.isEmpty() && records.isEmpty() && years.isEmpty()
        && ratings.empty())
        return;

    m_metadataFilling = true;
    vlog::line("Metadata", "Asking IGDB about " + std::to_string(years.size())
               + " release years, " + std::to_string(ratings.size()) + " ratings, "
               + std::to_string(records.size()) + " known games, "
               + std::to_string(steamIds.size()) + " owned Steam and "
               + std::to_string(epicTitles.size()) + " owned Epic games");

    QThread *thread = QThread::create([this, steamIds, epicTitles, records, years, ratings,
                                       stop = m_libraryStop]() mutable {
        const auto refreshRows = [&]() {
            if (!*stop)
                QMetaObject::invokeMethod(this, &VortexBridge::applyFilledMetadata,
                                          Qt::QueuedConnection);
        };
        const auto remember = [&](const QHash<QString, qint64> &ids) {
            if (*stop)
                return;
            QMetaObject::invokeMethod(this, [this, ids]() {
                const qint64 at = QDateTime::currentSecsSinceEpoch();
                for (auto it = ids.constBegin(); it != ids.constEnd(); ++it)
                    m_ownedIgdb.insert(it.key(), { it.value(), at });
                saveOwnedIgdbIds();
            }, Qt::QueuedConnection);
        };

        bool complete = true;
        try {
            int dated = 0;
            for (int start = 0; start < years.size() && !*stop; start += 500) {
                std::unordered_map<long long, int> found;
                for (const QJsonValue &value : askIgdb("games",
                         "fields first_release_date; where id = ("
                         + idList(years, start, 500).toStdString() + "); limit 500;")) {
                    const QJsonObject game = value.toObject();
                    const int year =
                        release_year_from_epoch(game.value("first_release_date").toInteger());
                    if (year != 0)
                        found[game.value("id").toInteger()] = year;
                }
                save_release_years(found);
                dated += static_cast<int>(found.size());
                refreshRows();
            }
            if (!years.isEmpty())
                vlog::line("Metadata", "Release years: " + std::to_string(dated) + " of "
                           + std::to_string(years.size()) + " found");

            const QList<qint64> rated(ratings.begin(), ratings.end());
            int changed = 0;
            for (int start = 0; start < rated.size() && !*stop; start += 500) {
                std::unordered_map<long long, double> found;
                for (const QJsonValue &value : askIgdb("games",
                         "fields " IGDB_RATING_FIELDS "; where id = ("
                         + idList(rated, start, 500).toStdString() + "); limit 500;")) {
                    const QJsonObject game = value.toObject();
                    const qint64 id = game.value("id").toInteger();
                    found[id] = ratingOf(game);
                    if (std::abs(found[id] - get_game_metadata(id).rating) >= 0.01)
                        ++changed;
                }
                const auto from = ratings.begin() + start;
                save_ratings({ from, from + std::min<qsizetype>(500, rated.size() - start) },
                             found);
                refreshRows();
            }
            if (!rated.isEmpty())
                vlog::line("Metadata", "Ratings: " + std::to_string(changed) + " of "
                           + std::to_string(rated.size()) + " changed");

            int matched = 0;
            for (int start = 0; start < steamIds.size() && !*stop; start += 200) {
                QHash<QString, qint64> ids;
                QStringList quoted;
                for (int i = start; i < std::min<int>(start + 200, int(steamIds.size())); ++i) {
                    ids.insert(LibraryFacts::steamKey(int(steamIds.at(i))), 0);
                    quoted << QStringLiteral("\"%1\"").arg(steamIds.at(i));
                }
                for (const QJsonValue &value : askIgdb("external_games",
                         "fields uid,game; where external_game_source = 1 & uid = ("
                         + quoted.join(',').toStdString() + "); limit 500;")) {
                    const QJsonObject link = value.toObject();
                    const QString key = LibraryFacts::steamKey(link.value("uid").toString().toInt());
                    const qint64 id = link.value("game").toInteger();
                    if (id <= 0 || ids.value(key, -1) != 0)
                        continue;
                    ids[key] = id;
                    records << id;
                    ++matched;
                }
                remember(ids);
            }
            if (!steamIds.isEmpty())
                vlog::line("Metadata", "Owned Steam games: " + std::to_string(matched) + " of "
                           + std::to_string(steamIds.size()) + " found");

            matched = 0;
            for (int start = 0; start < epicTitles.size() && !*stop; start += 60) {
                const int end = std::min<int>(start + 60, int(epicTitles.size()));
                QStringList names, slugs;
                for (int i = start; i < end; ++i) {
                    const QString &name = epicTitles.at(i).second;
                    names << '"' + QString::fromStdString(apicalypseQuoted(name)) + '"';
                    const QString slug = igdbSlug(name);
                    if (!slug.isEmpty())
                        slugs << '"' + slug + '"';
                }
                QString test = "name = (" + names.join(',') + ")";
                if (!slugs.isEmpty())
                    test = "(" + test + " | slug = (" + slugs.join(',') + "))";
                QHash<QString, QList<QJsonObject>> byTitle;
                for (const QJsonValue &value : askIgdb("games",
                         "fields name,first_release_date,parent_game,version_parent,"
                         "external_games.external_game_source; where platforms = ("
                         + std::to_string(kPcPlatform) + ") & " + test.toStdString()
                         + "; limit 500;")) {
                    const QJsonObject game = value.toObject();
                    byTitle[canonical(game.value("name").toString())] << game;
                }
                QHash<QString, qint64> ids;
                for (int i = start; i < end; ++i) {
                    const QString title = canonical(epicTitles.at(i).second);
                    const qint64 id = title.isEmpty() ? 0 : pickByTitle(byTitle.value(title));
                    ids.insert(epicTitles.at(i).first, id);
                    if (id > 0) {
                        records << id;
                        ++matched;
                    }
                }
                remember(ids);
            }
            if (!epicTitles.isEmpty())
                vlog::line("Metadata", "Owned Epic games: " + std::to_string(matched) + " of "
                           + std::to_string(epicTitles.size()) + " found");

            // The records themselves; one game can be on both stores.
            QSet<qint64> seen;
            QList<qint64> missing;
            for (const qint64 id : records) {
                if (seen.contains(id) || has_game_metadata(id))
                    continue;
                seen.insert(id);
                missing << id;
            }
            for (int start = 0; start < missing.size() && !*stop; start += 200) {
                const std::string ids = idList(missing, start, 200).toStdString();
                const QJsonArray games = askIgdb("games",
                    "fields name," IGDB_RATING_FIELDS ",first_release_date,genres.name,themes.name,"
                    "game_modes.name,involved_companies.company.name,"
                    "involved_companies.developer; where id = (" + ids + "); limit 500;");
                QHash<qint64, qint64> timeToBeat;
                for (const QJsonValue &value : askIgdb("game_time_to_beats",
                         "fields game_id,normally; where game_id = (" + ids + "); limit 500;")) {
                    const QJsonObject entry = value.toObject();
                    timeToBeat.insert(entry.value("game_id").toInteger(),
                                      entry.value("normally").toInteger());
                }
                std::vector<GameMetadata> batch;
                for (const QJsonValue &value : games) {
                    const QJsonObject game = value.toObject();
                    batch.push_back(metadataFrom(
                        game, timeToBeat.value(game.value("id").toInteger())));
                }
                save_game_metadata_batch(batch);
                refreshRows();
            }
            if (!missing.isEmpty())
                vlog::line("Metadata", "Stored records for " + std::to_string(missing.size())
                           + " games");
            // Games whose record was here already only needed their id.
            refreshRows();
        } catch (const std::exception &e) {
            complete = false;
            vlog::line("Metadata", std::string("IGDB lookup stopped: ") + e.what());
        }
        if (*stop)
            return;
        QMetaObject::invokeMethod(this, [this, complete]() {
            m_metadataFilling = false;
            // What was cut short may be asked for again; the next scan or
            // library refresh does.
            if (!complete)
                m_metadataFillAsked.clear();
            if (m_metadataFillQueued) {
                m_metadataFillQueued = false;
                if (complete)
                    queueMetadataFill();
            }
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start(QThread::LowPriority);
}

// ---- Rows, sorted and filtered ----------------------------------------------

QVariantList VortexBridge::allLibraryRows(bool withOwned) const {
    return withOwned ? m_gameList + m_ownedSteamGames + m_ownedEpicGames : m_gameList;
}

QVector<LibraryEntry> VortexBridge::libraryEntries(const QVariantList &rows) const {
    const std::unordered_set<std::string> favorites = favorite_game_names();
    std::unordered_set<std::string> playedNames;
    for (const QVariant &entry : m_playedLedger)
        playedNames.insert(make_canonical(entry.toMap().value("name").toString().toStdString()));

    QVector<LibraryEntry> entries;
    entries.reserve(rows.size());
    for (const QVariant &value : rows) {
        const QVariantMap row = value.toMap();
        LibraryEntry entry;
        entry.name        = row.value("name").toString();
        entry.source      = row.value("source").toString();
        entry.platform    = libraryPlatform(entry.source);
        entry.library     = libraryOrigin(entry.source, row.value("isEa").toBool(),
                                          row.value("isRiot").toBool());
        entry.genres      = splitLabels(row.value("tags").toString());
        entry.modes       = row.value("gameModes").toStringList();
        entry.rating      = row.value("rating").toDouble();
        entry.releaseYear = row.value("releaseYear").toInt();
        entry.playtime    = row.value("playtimeSeconds").toLongLong();
        entry.size        = row.value("sizeBytes", -1).toLongLong();
        entry.timeToBeat  = row.value("timeToBeatSeconds").toLongLong();
        entry.dateAdded   = row.value("dateAdded").toLongLong();
        entry.lastPlayed  = row.value("lastPlayedAt").toLongLong();
        entry.installed   = !row.value("notInstalled").toBool();
        const std::string name = make_canonical(entry.name.toStdString());
        entry.favorite    = favorites.count(name) > 0;
        entry.played      = entry.playtime > 0 || playedNames.count(name) > 0;
        entry.finished    = m_finished.contains(QString::fromStdString(name));
        entries << entry;
    }
    return entries;
}

QVariantList VortexBridge::libraryRows(QVariantMap filter, bool withOwned) const {
    const QVariantList rows = allLibraryRows(withOwned);
    QVariantList out;
    for (const int index : libraryOrder(libraryEntries(rows), LibraryFilter::fromMap(filter)))
        out << rows.at(index);
    return out;
}

QString VortexBridge::libraryOrderKey(QVariantMap filter, bool withOwned) const {
    QCryptographicHash hash(QCryptographicHash::Md5);
    for (const QVariant &value : libraryRows(filter, withOwned)) {
        const QVariantMap row = value.toMap();
        hash.addData((row.value("installDir").toString() + '|' + row.value("appid").toString()
                      + '|' + row.value("epicAppName").toString() + '\n').toUtf8());
    }
    return QString::fromLatin1(hash.result().toHex());
}

QVariantMap VortexBridge::libraryFacets(bool withOwned) const {
    const LibraryFacets facets =
        ::libraryFacets(libraryEntries(allLibraryRows(withOwned)));
    return { { "genres", facets.genres },       { "modes", facets.modes },
             { "platforms", facets.platforms }, { "libraries", facets.libraries },
             { "yearMin", facets.yearMin },     { "yearMax", facets.yearMax } };
}
