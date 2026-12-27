// VortexBridge's half of the profile page (ProfilePage.qml): the name and the
// two pictures, the figures behind the page, and finding out from Steam's store
// which of the played apps are not games. The sums are profile_stats.cpp.

#include "vortex_bridge.h"

#include "game_manager.h"
#include "stats_manager.h"
#include "vortex_log.h"

#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
#include <cmath>

namespace {

// The store allows about 200 calls in five minutes, the details page's own
// prefetch included -- see kSteamPrefetchIntervalMs in vortex_bridge.cpp.
constexpr int    kAppTypeIntervalMs = 1500;
constexpr int    kAppTypeRetryMs    = 10 * 60 * 1000;   // the store was out of reach
constexpr qint64 kAppTypeFresh      = 180LL * 24 * 60 * 60;
constexpr qint64 kAppTypeUnknown    = 30LL * 24 * 60 * 60;   // it had no answer
constexpr int    kNameLength        = 32;
constexpr int    kPictureEdge       = 3840;

QString filePath(const fs::path &path) {
    return QString::fromStdWString(path.wstring());
}

bool isPictureSlot(const QString &slot) {
    return slot == QLatin1String("avatar") || slot == QLatin1String("banner");
}

int steamAppOf(const QVariantMap &row) {
    const int appId = row.value("appid").toInt();
    return appId > 0 ? appId : row.value("steamAppId").toInt();
}

QString periodLabel(ProfileView view, const QDate &from, const QDate &to) {
    const QLocale english(QLocale::English);
    const int thisYear = QDate::currentDate().year();
    if (view == ProfileView::Monthly)
        return english.toString(from, "MMMM yyyy");
    const QString year = to.year() == thisYear ? QString() : english.toString(to, " yyyy");
    if (view == ProfileView::Hourly)
        return english.toString(from, "dddd d MMMM") + year;
    return english.toString(from, from.month() == to.month() ? "d" : "d MMMM")
           + QStringLiteral(" \u2013 ") + english.toString(to, "d MMMM") + year;
}

} // namespace

// ---- Set-up -----------------------------------------------------------------

void VortexBridge::startProfile() {
    QFile file(filePath(m_baseDir / "profile.json"));
    if (file.open(QIODevice::ReadOnly))
        m_profile = QJsonDocument::fromJson(file.readAll()).object();
    // Left by a picture that was chosen but never saved.
    for (const char *slot : { "avatar", "banner" })
        QFile::remove(filePath(profilePicturePath(slot, true)));

    QFile types(filePath(m_baseDir / "app_types.json"));
    if (types.open(QIODevice::ReadOnly)) {
        const QJsonObject apps = QJsonDocument::fromJson(types.readAll()).object()
                                     .value("apps").toObject();
        for (auto it = apps.begin(); it != apps.end(); ++it) {
            const QJsonObject entry = it.value().toObject();
            m_appTypes.insert(it.key().toInt(), { entry.value("tool").toBool(),
                                                  entry.value("known").toBool(),
                                                  entry.value("at").toInteger() });
        }
    }

    m_profileTimer = new QTimer(this);
    m_profileTimer->setSingleShot(true);
    m_profileTimer->setInterval(300);
    connect(m_profileTimer, &QTimer::timeout, this, &VortexBridge::refreshProfile);

    m_appTypeTimer = new QTimer(this);
    m_appTypeTimer->setSingleShot(true);
    connect(m_appTypeTimer, &QTimer::timeout, this, &VortexBridge::pumpAppTypes);

    // Every change to what was played arrives as one of these. The figures are
    // only worked out again while the page shows; which apps are games is asked
    // either way, so that it is known by the time the page is opened.
    for (const auto signal : { &VortexBridge::playedGamesChanged, &VortexBridge::finishedChanged,
                               &VortexBridge::useSteamPlaytimeChanged })
        connect(this, signal, this, [this]() {
            if (m_profileOpen && !m_profileTimer->isActive())
                m_profileTimer->start();
            if (!m_appTypeTimer->isActive() && !m_appTypeReply)
                m_appTypeTimer->start(kAppTypeIntervalMs);
        });
}

// ---- The figures ------------------------------------------------------------

void VortexBridge::setProfileOpen(bool open) {
    if (m_profileOpen == open)
        return;
    m_profileOpen = open;
    if (!open)
        return;
    refreshProfile();
    if (!m_appTypeTimer->isActive() && !m_appTypeReply)
        m_appTypeTimer->start(0);
}

bool VortexBridge::isToolRow(const QVariantMap &row) const {
    const int appId = steamAppOf(row);
    return appId > 0 && (isKnownSteamTool(appId) || m_appTypes.value(appId).tool);
}

void VortexBridge::refreshProfile() {
    QVector<ProfileGame> games;
    QVariantList art;
    const QVariantList rows = playedGames();
    for (const QVariant &entry : rows) {
        const QVariantMap row = entry.toMap();
        const QString name = row.value("name").toString();
        if (isToolRow(row))
            continue;
        ProfileGame game;
        game.key  = row.value(row.contains("playKey") ? "playKey" : "key").toString();
        game.name = name;
        game.canonical = QString::fromStdString(make_canonical(name.toStdString()));
        const QString genres = row.value("genres").toString();
        if (genres != QLatin1String("Unknown"))
            for (const QString &genre : genres.split(',', Qt::SkipEmptyParts))
                game.genres << genre.trimmed();
        game.seconds  = row.value("playtimeSeconds").toLongLong();
        game.finished = row.value("finished").toBool();
        games << game;
        art << row.value("heroPath");
    }

    const int run = ++m_profileRun;
    QThread *thread = QThread::create([this, run, games, art]() {
        QVector<ProfileSession> sessions;
        for (const RecordedSession &session : all_recorded_sessions())
            sessions.append({ QString::fromStdString(session.key),
                              QString::fromStdString(make_canonical(session.name)),
                              session.start, session.end, session.idle_seconds });
        matchSessions(sessions, games);
        const ProfileSummary summary = summarizeProfile(games);

        QVariantList genres;
        for (const ProfileGenre &genre : summary.genres)
            genres << QVariantMap{ { "name", genre.name.isEmpty() ? QStringLiteral("Unknown")
                                                                  : genre.name },
                                   { "known", !genre.name.isEmpty() },
                                   { "seconds", genre.seconds }, { "games", genre.games } };
        const QVariantMap stats{
            { "ready", true },
            { "played", summary.played },
            { "overAnHour", summary.overAnHour },
            { "finished", summary.finished },
            { "seconds", summary.seconds },
            { "genres", genres },
            { "topArt", summary.topGame >= 0 ? art.at(summary.topGame) : QVariant(QString()) },
        };
        QMetaObject::invokeMethod(this, [this, run, games, sessions, stats]() {
            if (run != m_profileRun)
                return;                       // a later change is on its way
            m_profileGames    = games;
            m_profileSessions = sessions;
            m_profileStats    = stats;
            emit profileStatsChanged();
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
}

QVariantMap VortexBridge::profileActivity(QString view, int back) const {
    const ProfileView kind = view == QLatin1String("Monthly") ? ProfileView::Monthly
                           : view == QLatin1String("Weekly")  ? ProfileView::Weekly
                                                              : ProfileView::Hourly;
    const ProfileActivity activity = ::profileActivity(
        m_profileSessions, kind, back, QDateTime::currentSecsSinceEpoch());

    QVariantList points;
    for (const ActivitySlot &slot : activity.points) {
        QVariantList games;
        for (const auto &[game, seconds] : slot.games)
            games << QVariantMap{ { "name", m_profileGames.value(game).name },
                                  { "seconds", seconds } };
        points << QVariantMap{ { "seconds", slot.seconds }, { "games", games } };
    }
    return { { "view", view },
             { "points", points },
             { "reached", activity.reached },
             { "seconds", activity.seconds },
             { "hasEarlier", activity.hasEarlier },
             { "firstDay", activity.from.toString(Qt::ISODate) },
             { "label", periodLabel(kind, activity.from, activity.to) } };
}

// ---- Which apps are games ---------------------------------------------------
//
// One request per app, longest played first, and only the app's number is sent.
// Until the store has answered, an app counts as a game: hiding a real one is
// worse than showing a tool.

void VortexBridge::pumpAppTypes() {
    if (m_appTypeReply)
        return;
    // The details prefetch shares the store's allowance and goes first.
    if (!m_steamPrefetchQueue.isEmpty()) {
        m_appTypeTimer->start(5 * kAppTypeIntervalMs);
        return;
    }

    const qint64 now = QDateTime::currentSecsSinceEpoch();
    int next = 0;
    qint64 most = 0;
    for (const QVariant &entry : playedGames()) {
        const QVariantMap row = entry.toMap();
        const int appId = steamAppOf(row);
        const qint64 seconds = row.value("playtimeSeconds").toLongLong();
        if (appId <= 0 || seconds <= most || isKnownSteamTool(appId))
            continue;
        const AppType type = m_appTypes.value(appId);
        const qint64 age = now - type.at;
        if (type.at > 0 && age >= 0 && age < (type.known ? kAppTypeFresh : kAppTypeUnknown))
            continue;
        next = appId;
        most = seconds;
    }
    if (next == 0) {
        if (m_appTypesUnsaved > 0)
            saveAppTypes();
        return;
    }

    if (!m_network) m_network = new QNetworkAccessManager(this);
    QUrl url(QStringLiteral("https://store.steampowered.com/api/appdetails"));
    url.setQuery(QStringLiteral("appids=%1&filters=basic,genres,categories").arg(next));
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, "VortexLauncher/1.0");
    request.setTransferTimeout(20000);
    m_appTypeReply = m_network->get(request);
    connect(m_appTypeReply, &QNetworkReply::finished, this, [this, next]() {
        QNetworkReply *reply = m_appTypeReply;
        m_appTypeReply = nullptr;
        reply->deleteLater();
        const QJsonObject app = QJsonDocument::fromJson(reply->readAll()).object()
                                    .value(QString::number(next)).toObject();
        if (reply->error() != QNetworkReply::NoError || !app.contains("success")) {
            if (m_appTypesUnsaved > 0)
                saveAppTypes();
            m_appTypeTimer->start(kAppTypeRetryMs);
            return;
        }
        const bool known = app.value("success").toBool();
        const bool tool  = known && steamAppIsTool(app.value("data").toObject());
        m_appTypes.insert(next, { tool, known, QDateTime::currentSecsSinceEpoch() });
        if (++m_appTypesUnsaved >= 10)
            saveAppTypes();
        if (tool) {
            vlog::line("Profile", "Steam app " + std::to_string(next) + " is not a game");
            if (m_profileOpen && !m_profileTimer->isActive())
                m_profileTimer->start();
        }
        m_appTypeTimer->start(kAppTypeIntervalMs);
    });
}

void VortexBridge::saveAppTypes() {
    QJsonObject apps;
    for (auto it = m_appTypes.constBegin(); it != m_appTypes.constEnd(); ++it)
        apps.insert(QString::number(it.key()), QJsonObject{ { "tool", it->tool },
                                                            { "known", it->known },
                                                            { "at", it->at } });
    QSaveFile file(filePath(m_baseDir / "app_types.json"));
    if (!file.open(QIODevice::WriteOnly))
        return;
    file.write(QJsonDocument(QJsonObject{ { "apps", apps } }).toJson(QJsonDocument::Compact));
    if (file.commit())
        m_appTypesUnsaved = 0;
}

// ---- Name and pictures ------------------------------------------------------

fs::path VortexBridge::profilePicturePath(const QString &slot, bool staged) const {
    return m_baseDir / ("profile_" + slot.toStdString() + (staged ? ".new.png" : ".png"));
}

// The picture is kept whole, with the zoom and the point of it at the middle of
// its frame, so it can be adjusted again and fits a frame of any size.
QVariantMap VortexBridge::profile() const {
    QVariantMap out;
    const QString name = m_profile.value("name").toString();
    out["name"] = name.isEmpty() ? QStringLiteral("Player") : name;
    for (const QString slot : { QStringLiteral("avatar"), QStringLiteral("banner") }) {
        const QFileInfo file(filePath(profilePicturePath(slot, false)));
        if (!file.exists())
            continue;
        const QJsonObject fit = m_profile.value(slot).toObject();
        out[slot] = QVariantMap{
            // The time it was written keeps a replaced picture from being
            // answered from the image cache.
            { "url", QUrl::fromLocalFile(file.absoluteFilePath()).toString()
                     + QStringLiteral("?r=%1").arg(file.lastModified().toMSecsSinceEpoch()) },
            { "zoom", std::clamp(fit.value("zoom").toDouble(1.0), 1.0, 3.0) },
            { "cx",   std::clamp(fit.value("cx").toDouble(0.5), 0.0, 1.0) },
            { "cy",   std::clamp(fit.value("cy").toDouble(0.5), 0.0, 1.0) },
        };
    }
    return out;
}

void VortexBridge::saveProfile() {
    QSaveFile file(filePath(m_baseDir / "profile.json"));
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(m_profile).toJson(QJsonDocument::Indented));
        file.commit();
    }
    emit profileChanged();
}

void VortexBridge::setProfileName(QString name) {
    name = name.simplified().left(kNameLength).trimmed();
    if (name == m_profile.value("name").toString())
        return;
    m_profile["name"] = name;
    saveProfile();
}

void VortexBridge::stageProfilePicture(QString slot, QString fileUrl) {
    if (!isPictureSlot(slot))
        return;
    const QUrl url(fileUrl);
    const QString source = url.isLocalFile() ? url.toLocalFile() : fileUrl;
    const QString target = filePath(profilePicturePath(slot, true));
    const int run = ++m_pictureRun;

    // Reading and shrinking a camera's photo takes a moment.
    QThread *thread = QThread::create([this, slot, source, target, run]() {
        QImageReader reader(source);
        reader.setDecideFormatFromContent(true);
        reader.setAutoTransform(true);        // photos taken with the phone turned
        const QSize size = reader.size();
        if (std::max(size.width(), size.height()) > kPictureEdge)
            reader.setScaledSize(size.scaled(kPictureEdge, kPictureEdge, Qt::KeepAspectRatio));
        const QImage image = reader.read();
        const bool readable = !image.isNull();
        const bool saved = readable && image.save(target, "PNG");
        QMetaObject::invokeMethod(this, [this, slot, target, run, readable, saved]() {
            if (run != m_pictureRun)
                return;                       // another one was picked since
            if (!saved) {
                emit profilePictureFailed(readable
                    ? QStringLiteral("The picture could not be saved.")
                    : QStringLiteral("That file could not be opened as a picture."));
                return;
            }
            emit profilePictureStaged(slot, QUrl::fromLocalFile(target).toString()
                                                + QStringLiteral("?r=%1").arg(
                                                      QDateTime::currentMSecsSinceEpoch()));
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
}

void VortexBridge::saveProfilePicture(QString slot, double zoom, double cx, double cy) {
    if (!isPictureSlot(slot))
        return;
    const fs::path staged = profilePicturePath(slot, true);
    std::error_code ec;
    if (fs::exists(staged, ec)) {
        fs::rename(staged, profilePicturePath(slot, false), ec);
        if (ec) {
            emit profilePictureFailed(QStringLiteral("The picture could not be saved."));
            return;
        }
    }
    m_profile[slot] = QJsonObject{ { "zoom", zoom }, { "cx", cx }, { "cy", cy } };
    saveProfile();
}

void VortexBridge::discardProfilePicture(QString slot) {
    ++m_pictureRun;                           // one still being read is not wanted either
    if (isPictureSlot(slot))
        QFile::remove(filePath(profilePicturePath(slot, true)));
}
