#ifndef PROFILE_STATS_H
#define PROFILE_STATS_H

#include <QDate>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QTimeZone>
#include <QVector>

// The figures on the profile page (ProfilePage.qml), on plain records so they
// can be tested without the launcher (tests/profile_stats_test.cpp).
// vortex_bridge_profile.cpp builds the records from the Played tab's rows and
// the session log.

struct ProfileGame {
    QString     key;         // the playtime key its row is filed under
    QString     canonical;   // make_canonical() of the name
    QString     name;
    QStringList genres;      // empty when nothing knows them
    qint64      seconds = 0; // as the Played tab shows it
    bool        finished = false;
};

struct ProfileSession {
    QString key;
    QString canonical;
    qint64  start = 0;       // seconds since the epoch
    qint64  end   = 0;
    qint64  idle  = 0;
    int     game  = -1;      // index into the games, set by matchSessions()
};

struct ProfileGenre {
    QString name;            // empty: games no genre is known for
    qint64  seconds = 0;
    int     games = 0;
};

struct ProfileSummary {
    int    played = 0;
    int    overAnHour = 0;
    int    finished = 0;
    qint64 seconds = 0;
    int    topGame = -1;     // index of the most played, -1 with none
    // Most hours first, the unknown ones last. A game counts in full toward
    // each of its genres, so these add up to more than `seconds`.
    QVector<ProfileGenre> genres;
};

// Points each session at its game: by key, else by title, since a title that
// resolved to another id since then is filed under another key. A session of a
// game that is not in the list (removed, or not a game) keeps -1.
void matchSessions(QVector<ProfileSession> &sessions, const QVector<ProfileGame> &games);

ProfileSummary summarizeProfile(const QVector<ProfileGame> &games);

enum class ProfileView { Hourly, Weekly, Monthly };   // a day, a week, a month

struct ActivitySlot {
    double seconds = 0;
    QVector<QPair<int, double>> games;   // game index and its share, most first
};

struct ProfileActivity {
    QDate  from, to;         // first and last day shown
    double seconds = 0;
    bool   hasEarlier = false;
    // 24 hours, 7 days or the month's days. `reached` of them have begun; the
    // line stops there rather than dropping to zero for hours still to come.
    QVector<ActivitySlot> points;
    int    reached = 0;
};

// The hours played in the period `back` periods before the one `now` is in.
// Idle is taken out evenly over its session, since the log does not say when it
// happened. Time two games ran at once counts once, shared between them, so no
// hour holds more than an hour.
ProfileActivity profileActivity(const QVector<ProfileSession> &sessions, ProfileView view,
                                int back, qint64 now,
                                const QTimeZone &zone = QTimeZone::systemTimeZone());

// Whether a Steam app is a program rather than a game, from the `data` object
// of the store's appdetails answer. Steam's own type is not enough: it files
// Wallpaper Engine as a game. Unsure counts as a game.
bool steamAppIsTool(const QJsonObject &data);

// Tools the store's answer would not give away, and the two most common ones
// so that they are known before the store was asked.
bool isKnownSteamTool(int appId);

#endif // PROFILE_STATS_H
