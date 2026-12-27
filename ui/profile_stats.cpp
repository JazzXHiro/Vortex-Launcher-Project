#include "profile_stats.h"

#include <QDateTime>
#include <QHash>
#include <QJsonArray>
#include <QSet>

#include <algorithm>

void matchSessions(QVector<ProfileSession> &sessions, const QVector<ProfileGame> &games) {
    QHash<QString, int> byKey, byTitle;
    for (int i = 0; i < games.size(); ++i) {
        if (!games[i].key.isEmpty())
            byKey.insert(games[i].key, i);
        if (!games[i].canonical.isEmpty())
            byTitle.insert(games[i].canonical, i);
    }
    for (ProfileSession &session : sessions) {
        session.game = byKey.value(session.key, -1);
        if (session.game < 0)
            session.game = byTitle.value(session.canonical, -1);
    }
}

ProfileSummary summarizeProfile(const QVector<ProfileGame> &games) {
    ProfileSummary out;
    QHash<QString, int> at;
    for (int i = 0; i < games.size(); ++i) {
        const ProfileGame &game = games[i];
        const qint64 seconds = std::max<qint64>(0, game.seconds);
        ++out.played;
        out.overAnHour += seconds >= 3600;
        out.finished += game.finished;
        out.seconds += seconds;
        if (seconds > 0 && (out.topGame < 0 || seconds > games[out.topGame].seconds))
            out.topGame = i;

        QStringList genres = game.genres;
        genres.removeDuplicates();
        if (genres.isEmpty())
            genres << QString();
        for (const QString &name : std::as_const(genres)) {
            auto found = at.constFind(name);
            if (found == at.constEnd()) {
                found = at.insert(name, int(out.genres.size()));
                out.genres.append({ name, 0, 0 });
            }
            out.genres[*found].seconds += seconds;
            ++out.genres[*found].games;
        }
    }
    std::sort(out.genres.begin(), out.genres.end(),
              [](const ProfileGenre &a, const ProfileGenre &b) {
        if (a.name.isEmpty() != b.name.isEmpty()) return b.name.isEmpty();
        if (a.seconds != b.seconds) return a.seconds > b.seconds;
        if (a.games != b.games) return a.games > b.games;
        return a.name < b.name;
    });
    return out;
}

ProfileActivity profileActivity(const QVector<ProfileSession> &sessions, ProfileView view,
                                int back, qint64 now, const QTimeZone &zone) {
    ProfileActivity out;
    back = std::max(0, back);
    const QDate today = QDateTime::fromSecsSinceEpoch(now, zone).date();
    switch (view) {
    case ProfileView::Hourly:
        out.from = out.to = today.addDays(-back);
        break;
    case ProfileView::Weekly:
        out.from = today.addDays(1 - today.dayOfWeek() - 7 * back);   // from Monday
        out.to   = out.from.addDays(6);
        break;
    case ProfileView::Monthly:
        out.from = QDate(today.year(), today.month(), 1).addMonths(-back);
        out.to   = out.from.addMonths(1).addDays(-1);
        break;
    }

    // Where each slot starts, plus the end of the last. By the local clock, so
    // a day with 23 or 25 hours still ends at midnight.
    QVector<qint64> edges;
    if (view == ProfileView::Hourly) {
        edges << out.from.startOfDay(zone).toSecsSinceEpoch();
        for (int hour = 1; hour < 24; ++hour)
            edges << std::max(edges.last(), QDateTime(out.from, QTime(hour, 0), zone)
                                                .toSecsSinceEpoch());
    } else {
        for (QDate day = out.from; day <= out.to; day = day.addDays(1))
            edges << day.startOfDay(zone).toSecsSinceEpoch();
    }
    edges << out.to.addDays(1).startOfDay(zone).toSecsSinceEpoch();

    out.points.resize(edges.size() - 1);
    for (int i = 0; i < out.points.size(); ++i)
        out.reached += edges[i] <= now;

    // Every moment something changes: a session starting or ending, or a slot
    // turning over. Between two of them the same games run throughout.
    QVector<const ProfileSession *> inside;
    QVector<qint64> cuts = edges;
    for (const ProfileSession &session : sessions) {
        if (session.game < 0 || session.end <= session.start)
            continue;
        out.hasEarlier = out.hasEarlier || session.start < edges.first();
        if (session.end <= edges.first() || session.start >= edges.last())
            continue;
        inside << &session;
        cuts << std::max(session.start, edges.first()) << std::min(session.end, edges.last());
    }
    std::sort(cuts.begin(), cuts.end());
    cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());

    QVector<QHash<int, double>> shares(out.points.size());
    for (int c = 0; c + 1 < cuts.size(); ++c) {
        const qint64 from = cuts[c], to = cuts[c + 1];
        // The busiest session of each game: the launcher and the tray may both
        // have logged a stretch of the same one.
        QHash<int, double> running;
        for (const ProfileSession *session : std::as_const(inside)) {
            if (session->start > from || session->end < to)
                continue;
            const double length = double(session->end - session->start);
            const double active =
                std::clamp(1.0 - double(session->idle) / length, 0.0, 1.0);
            double &kept = running[session->game];
            kept = std::max(kept, active);
        }
        if (running.isEmpty())
            continue;
        const int slot = int(std::upper_bound(edges.cbegin(), edges.cend(), from)
                             - edges.cbegin()) - 1;
        for (auto it = running.cbegin(); it != running.cend(); ++it)
            shares[slot][it.key()] += double(to - from) * it.value() / double(running.size());
    }

    for (int i = 0; i < out.points.size(); ++i) {
        ActivitySlot &slot = out.points[i];
        for (auto it = shares[i].cbegin(); it != shares[i].cend(); ++it) {
            if (it.value() <= 0)
                continue;
            slot.games.append({ it.key(), it.value() });
            slot.seconds += it.value();
        }
        std::sort(slot.games.begin(), slot.games.end(), [](const auto &a, const auto &b) {
            return a.second != b.second ? a.second > b.second : a.first < b.first;
        });
        out.seconds += slot.seconds;
    }
    return out;
}

bool steamAppIsTool(const QJsonObject &data) {
    const QString type = data.value("type").toString();
    if (type.isEmpty())
        return false;
    if (type != QLatin1String("game") && type != QLatin1String("demo"))
        return true;

    // By id: the store names genres in the language it was asked in.
    // Accounting, Animation & Modeling, Audio Production, Design &
    // Illustration, Education, Photo Editing, Software Training, Utilities,
    // Video Production, Web Publishing, Game Development.
    static const QSet<int> software = { 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60 };
    // Action, Strategy, RPG, Racing, Sports, Adventure, Simulation, Massively
    // Multiplayer. Not Casual or Indie, which tools carry as well.
    static const QSet<int> gameplay = { 1, 2, 3, 9, 18, 25, 28, 29 };
    // Multi-player, Single-player, Co-op, MMO, shared screen, cross-platform
    // multiplayer, online PvP, shared-screen PvP, online co-op, shared-screen
    // co-op, LAN PvP, LAN co-op, PvP.
    static const QSet<int> playModes = { 1, 2, 9, 20, 24, 27, 36, 37, 38, 39, 47, 48, 49 };

    // Genre ids come as strings, category ids as numbers.
    const auto holds = [&data](const char *list, const QSet<int> &wanted) {
        for (const QJsonValue &entry : data.value(QLatin1String(list)).toArray())
            if (wanted.contains(entry.toObject().value("id").toVariant().toInt()))
                return true;
        return false;
    };
    if (!holds("genres", software))
        return false;
    return !holds("categories", playModes) || !holds("genres", gameplay);
}

bool isKnownSteamTool(int appId) {
    switch (appId) {
    case 431960:   // Wallpaper Engine
    case 993090:   // Lossless Scaling
    case 388080:   // Borderless Gaming
    case 250820:   // SteamVR
        return true;
    }
    return false;
}
