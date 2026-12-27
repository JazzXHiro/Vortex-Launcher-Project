// The profile page's figures (ui/profile_stats.cpp).
// Build with -DVORTEX_BUILD_TESTS=ON, run VortexProfileStatsTest.exe.

#include "profile_stats.h"
#include "stats_manager.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QJsonArray>
#include <QTemporaryDir>

#include <cmath>
#include <cstdio>

static int g_failed = 0;
static int g_checks = 0;

static void check(bool ok, const QString &what) {
    ++g_checks;
    if (!ok) {
        ++g_failed;
        std::printf("FAIL  %s\n", qPrintable(what));
    }
}

static void near(const QString &what, double got, double wanted) {
    check(std::abs(got - wanted) < 0.01,
          what + QString("  got %1, wanted %2").arg(got).arg(wanted));
}

static const QTimeZone kIndia("Asia/Kolkata");

static qint64 at(int y, int mo, int d, int h = 0, int mi = 0, const QTimeZone &zone = kIndia) {
    return QDateTime(QDate(y, mo, d), QTime(h, mi), zone).toSecsSinceEpoch();
}

static ProfileSession play(int game, qint64 start, qint64 end, qint64 idle = 0) {
    ProfileSession s;
    s.start = start; s.end = end; s.idle = idle; s.game = game;
    return s;
}

static void testSummary() {
    const QVector<ProfileGame> games = {
        { "igdb_1", "alpha", "Alpha", { "Action", "RPG" }, 7200, true },
        { "igdb_2", "beta",  "Beta",  { "RPG" },           3600, false },
        { "igdb_3", "gamma", "Gamma", {},                  100000, true },
        { "igdb_4", "delta", "Delta", { "Puzzle" },        0, false },   // marked by hand
    };
    QVector<ProfileSession> sessions = {
        { "igdb_1", "alpha", 1000, 1000 + 7200, 0 },
        { "igdb_9", "beta",  1000, 1000 + 2000, 200 },     // an older key
        { "igdb_8", "removed", 1000, 5000, 0 },
    };
    matchSessions(sessions, games);
    check(sessions[0].game == 0 && sessions[1].game == 1 && sessions[2].game == -1,
          "sessions go to their games by key, then title");

    const ProfileSummary s = summarizeProfile(games);
    check(s.played == 4 && s.overAnHour == 3 && s.finished == 2, "counts");
    check(s.seconds == 110800, "total is the plain sum");
    check(s.topGame == 2, "top game");
    QStringList got;
    for (const ProfileGenre &g : s.genres)
        got << QString("%1=%2/%3").arg(g.name).arg(g.seconds).arg(g.games);
    check(got.join(' ') == "RPG=10800/2 Action=7200/1 Puzzle=0/1 =100000/1",
          "every genre gets the full hours, unknown last: " + got.join(' '));

    const ProfileSummary none = summarizeProfile({});
    check(none.played == 0 && none.topGame == -1 && none.genres.isEmpty(), "nothing played");
}

static void testActivity() {
    const qint64 now = at(2026, 12, 27, 15, 30);

    ProfileActivity day = profileActivity({ play(0, at(2026, 12, 27, 10, 40), at(2026, 12, 27, 12, 10)) },
                                          ProfileView::Hourly, 0, now, kIndia);
    check(day.points.size() == 24 && day.reached == 16, "a day has 24 hours, 16 begun by 15:30");
    near("10:00 gets its 20 minutes", day.points[10].seconds, 1200);
    near("11:00 is full", day.points[11].seconds, 3600);
    near("12:00 gets 10 minutes", day.points[12].seconds, 600);
    near("the day's total", day.seconds, 5400);
    check(!day.hasEarlier, "nothing before the first session");

    // Across midnight, a month's end and New Year.
    const QVector<ProfileSession> eve = { play(0, at(2026, 12, 31, 23, 0), at(2027, 1, 1, 2, 0)) };
    const qint64 jan = at(2027, 1, 1, 12, 0);
    near("New Year's Day keeps two hours",
         profileActivity(eve, ProfileView::Hourly, 0, jan, kIndia).seconds, 7200);
    near("New Year's Eve keeps one",
         profileActivity(eve, ProfileView::Hourly, 1, jan, kIndia).seconds, 3600);
    ProfileActivity dec = profileActivity(eve, ProfileView::Monthly, 1, jan, kIndia);
    check(dec.points.size() == 31 && dec.from == QDate(2026, 12, 1) && dec.reached == 31, "December");
    near("the 31st", dec.points[30].seconds, 3600);
    ProfileActivity week = profileActivity(eve, ProfileView::Weekly, 0, jan, kIndia);
    check(week.from == QDate(2026, 12, 28) && week.to == QDate(2027, 1, 3) && week.reached == 5,
          "the week runs Monday to Sunday over New Year");
    near("the week has all three hours", week.seconds, 10800);
    check(profileActivity(eve, ProfileView::Monthly, 0, jan, kIndia).hasEarlier, "earlier exists");
    check(profileActivity({}, ProfileView::Monthly, 11, at(2028, 1, 31), kIndia).points.size() == 28,
          "February 2027 from 31 January 2028");
    check(profileActivity({}, ProfileView::Monthly, 0, at(2028, 2, 29), kIndia).points.size() == 29,
          "a leap February");

    // Idle comes out evenly.
    day = profileActivity({ play(0, at(2026, 12, 27, 10), at(2026, 12, 27, 12), 3600) },
                          ProfileView::Hourly, 0, now, kIndia);
    near("idle, first hour", day.points[10].seconds, 1800);
    near("idle, second hour", day.points[11].seconds, 1800);
    near("all idle", profileActivity({ play(0, at(2026, 12, 27, 10), at(2026, 12, 27, 12), 9999) },
                                     ProfileView::Hourly, 0, now, kIndia).seconds, 0);

    // Two games at once: the hour counts once, shared.
    day = profileActivity({ play(0, at(2026, 12, 27, 10), at(2026, 12, 27, 11)),
                            play(1, at(2026, 12, 27, 10, 30), at(2026, 12, 27, 11)) },
                          ProfileView::Hourly, 0, now, kIndia);
    near("an hour stays an hour", day.points[10].seconds, 3600);
    check(day.points[10].games.size() == 2 && day.points[10].games[0].first == 0, "both games listed");
    near("the longer one's share", day.points[10].games[0].second, 2700);
    near("the shorter one's share", day.points[10].games[1].second, 900);
    near("one game logged twice counts once",
         profileActivity({ play(0, at(2026, 12, 27, 10), at(2026, 12, 27, 11)),
                           play(0, at(2026, 12, 27, 10), at(2026, 12, 27, 11)) },
                         ProfileView::Hourly, 0, now, kIndia).seconds, 3600);
    near("a session of no known game is left out",
         profileActivity({ play(-1, at(2026, 12, 27, 10), at(2026, 12, 27, 11)) },
                         ProfileView::Hourly, 0, now, kIndia).seconds, 0);

    // Clocks going forward and back.
    const QTimeZone berlin("Europe/Berlin");
    day = profileActivity({ play(0, at(2026, 3, 29, 0, 0, berlin), at(2026, 3, 30, 0, 0, berlin)) },
                          ProfileView::Hourly, 0, at(2026, 3, 29, 20, 0, berlin), berlin);
    near("a 23-hour day", day.seconds, 23 * 3600);
    near("its missing hour is empty", day.points[2].seconds, 0);
    day = profileActivity({ play(0, at(2026, 10, 25, 0, 0, berlin), at(2026, 10, 26, 0, 0, berlin)) },
                          ProfileView::Hourly, 0, at(2026, 10, 25, 20, 0, berlin), berlin);
    near("a 25-hour day", day.seconds, 25 * 3600);
}

static void testLog() {
    QTemporaryDir dir;
    QFile file(dir.filePath("playtime_sessions.log"));
    if (!file.open(QIODevice::WriteOnly)) return check(false, "temporary log");
    file.write("# Vortex Playtime Sessions\r\n"
               "igdb_1 | Old Line | 1800 | 2026-04-20 Mon 19:00:00 | 2026-04-20 Mon 19:30:00\r\n"
               "igdb_2 | Odd | Name | 3600 | 2026-04-21 Tue 19:00:00 | 2026-04-21 Tue 20:00:00 | 60\n"
               "igdb_2 | Too Idle | 60 | 2026-04-22 Wed 19:00:00 | 2026-04-22 Wed 19:01:00 | 500\n"
               "igdb_22 | Other | 60 | 2026-04-22 Wed 19:00:00 | 2026-04-22 Wed 19:01:00 | 0\n"
               "igdb_3 | Broken | 60 | yesterday | today | 0\n\n");
    file.close();
    init_stats_manager(dir.path().toStdString());
    const auto all = all_recorded_sessions();
    check(all.size() == 4, "readable lines only");
    if (all.size() != 4) return;
    check(all[0].name == "Old Line" && all[0].idle_seconds == 0 && all[0].end - all[0].start == 1800,
          "a line from before idle was kept");
    check(all[1].key == "igdb_2" && all[1].name == "Odd | Name" && all[1].idle_seconds == 60
              && all[1].end - all[1].start == 3600, "a name holding a pipe");
    check(all[2].idle_seconds == 60, "idle never exceeds the session");
    check(recorded_sessions("igdb_2").size() == 2 && recorded_sessions("igdb_1").size() == 1,
          "one game's sessions, and not those of a longer key");
}

static void testTools() {
    // The store's answers on 2026-12-27: genre ids, then category ids.
    struct App { const char *name; bool tool; const char *type, *genres, *categories; };
    static const App apps[] = {
        { "Terraria",            false, "game", "1 25 23 3", "2 1 49 36 9 38 22 28 29 30 23 41 42 43 62" },
        { "RPG Maker MZ",        true, "game", "3 53 54 59 60", "30 18" },
        { "The Sims 4",          false, "game", "25 4 28 37", "2 29 35 76 74 79 69 70 42" },
        { "VTube Studio",        true, "game", "23 51 58", "2 30" },
        { "OBS Studio",          true, "game", "57 58", "" },
        { "3DMark",              true, "game", "57", "22 29 25" },
        { "Marvel Rivals",       false, "game", "1 25 4 29 9 3 2 37", "1 49 36 9 38 27 22 28 35 55 56 57 58 62" },
        { "Krita",               true, "game", "23 51 53 55", "2 23" },
        { "AION 2",              false, "game", "1 25 29 3 37", "1 20 49 36 9 38 35 64 67 66 82 68 69 65 70 62" },
        { "Blender",             true, "game", "51 53 58", "" },
        { "Stardew Valley",      false, "game", "23 3 28", "2 1 9 38 48 39 24 22 28 29 23 41 42 44 62" },
        { "Aseprite",            true, "game", "51 53 60", "62" },
        { "Wallpaper Engine",    true, "game", "4 23 51 53 55 57", "22 29 51 30 17 61" },
        { "Fences 3",            true, "game", "57", "" },
        { "Portal 2",            false, "game", "1 25", "2 1 9 38 39 24 22 28 29 13 51 30 67 68 74 55 56 57 58 79 59 69 70 23 15 17 14 41 42 43 44 62" },
        { "Soundpad",            true, "game", "52 57", "62" },
        { "Counter-Strike 2",    false, "game", "1 37", "1 27 29 51 30 35 64 67 66 68 74 69 70 8 15 41 42 43 63" },
        { "Lossless Scaling",    true, "game", "57", "" },
        { "a soundtrack",        true,  "music", "", "" },
        { "a demo",              false, "demo", "1", "2" },
        { "no genres",           false, "game", "", "2" },
        { "an empty answer",     false, "", "", "" },
    };
    for (const App &app : apps) {
        QJsonArray genres, categories;
        for (const QString &id : QString(app.genres).split(' ', Qt::SkipEmptyParts))
            genres << QJsonObject{ { "id", id } };
        for (const QString &id : QString(app.categories).split(' ', Qt::SkipEmptyParts))
            categories << QJsonObject{ { "id", id.toInt() } };
        QJsonObject data{ { "genres", genres }, { "categories", categories } };
        if (*app.type) data["type"] = app.type;
        check(steamAppIsTool(data) == app.tool, QString("%1 tool").arg(app.name));
    }
    check(!steamAppIsTool({}), "no answer counts as a game");
    check(isKnownSteamTool(431960) && isKnownSteamTool(250820) && !isKnownSteamTool(730), "known tools");
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    testSummary();
    testActivity();
    testLog();
    testTools();
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
