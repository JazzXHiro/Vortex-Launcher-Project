// The Library tab's sorting and filtering (ui/library_query.cpp) and its record
// of dates added and sizes (ui/library_facts.cpp).
// Build with -DVORTEX_BUILD_TESTS=ON, run VortexLibraryQueryTest.exe.

#include "library_facts.h"
#include "library_query.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <cstdio>
#include <functional>

static int g_failed = 0;
static int g_checks = 0;

static void check(bool ok, const QString &what) {
    ++g_checks;
    if (!ok) {
        ++g_failed;
        std::printf("FAIL  %s\n", qPrintable(what));
    }
}

static void same(const QString &what, const QString &got, const QString &wanted) {
    check(got == wanted, what + "\n      got    " + got + "\n      wanted " + wanted);
}

static LibraryEntry game(const char *name, const std::function<void(LibraryEntry &)> &set = {}) {
    LibraryEntry e;
    e.name = QString::fromUtf8(name);
    e.source = "Steam";
    if (set) set(e);
    e.platform = libraryPlatform(e.source);
    e.library = libraryOrigin(e.source, false, false);
    return e;
}

static QString names(const QVector<LibraryEntry> &games, const LibraryFilter &filter) {
    QStringList out;
    for (const int i : libraryOrder(games, filter)) out << games[i].name;
    return out.join(' ');
}

static void testSorting() {
    // B and D have no value for anything; E ties with A on everything.
    const auto full = [](int n) {
        return [n](LibraryEntry &e) {
            e.rating = n * 10.5; e.releaseYear = 2000 + n; e.playtime = n * 60;
            e.size = n * 1000LL; e.timeToBeat = n * 3600; e.dateAdded = n * 100;
            e.lastPlayed = n * 50;
        };
    };
    const QVector<LibraryEntry> games = {
        game("D"), game("C", full(3)), game("E", full(1)), game("B"), game("A", full(1)),
        game("F", full(2)),
    };
    for (const char *by : { "rating", "releaseYear", "timePlayed", "size", "timeToBeat",
                            "dateAdded", "lastPlayed" }) {
        LibraryFilter f;
        f.sortBy = by;
        same(QString(by) + " up", names(games, f), "A E F C B D");
        f.descending = true;
        same(QString(by) + " down", names(games, f), "C F A E B D");
    }
    LibraryFilter f;
    same("name up", names(games, f), "A B C D E F");
    f.descending = true;
    same("name down", names(games, f), "F E D C B A");
    f.sortBy = "none";
    same("unsorted, down", names(games, f), "D C E B A F");
    f.descending = false;
    same("unsorted, up", names(games, f), "D C E B A F");
    f.yearFrom = 2002;
    same("unsorted, filtered", names(games, f), "C F");

    f = {};
    same("names ignore case and count", names({ game("portal10"), game("Portal2"), game("abzu") }, f),
         "abzu Portal2 portal10");

    // An empty folder measures 0 bytes, which is a size; a game that is not
    // installed has none, whatever was measured before.
    f.sortBy = "size";
    same("size of nothing, and of nothing installed",
         names({ game("Gone", [](LibraryEntry &e) { e.size = 5; e.installed = false; }),
                 game("Big", [](LibraryEntry &e) { e.size = 9; }),
                 game("Empty", [](LibraryEntry &e) { e.size = 0; }) }, f),
         "Empty Big Gone");
}

static void testFiltering() {
    const QVector<LibraryEntry> games = {
        game("Rpg", [](LibraryEntry &e) { e.genres = { "RPG", "Indie" }; e.modes = { "Single player" };
                                          e.releaseYear = 2010; e.favorite = true; e.played = true; }),
        game("Race", [](LibraryEntry &e) { e.genres = { "Racing" }; e.modes = { "Multiplayer", "Split screen" };
                                           e.releaseYear = 2015; e.source = "PS2"; }),
        game("Shop", [](LibraryEntry &e) { e.genres = { "Indie" }; e.modes = { "Co-operative" };
                                           e.releaseYear = 2020; e.source = "Epic"; e.installed = false; }),
        game("Bare", [](LibraryEntry &e) { e.source = "Local"; e.finished = true; }),
    };
    const auto with = [&](const std::function<void(LibraryFilter &)> &set) {
        LibraryFilter f;
        set(f);
        return names(games, f);
    };
    same("nothing ticked", with([](LibraryFilter &) {}), "Bare Race Rpg Shop");

    same("installed", with([](LibraryFilter &f) { f.status = { "installed" }; }), "Bare Race Rpg");
    same("not installed", with([](LibraryFilter &f) { f.status = { "notInstalled" }; }), "Shop");
    same("both", with([](LibraryFilter &f) { f.status = { "installed", "notInstalled" }; }),
         "Bare Race Rpg Shop");
    same("favorite or finished", with([](LibraryFilter &f) { f.status = { "favorite", "finished" }; }),
         "Bare Rpg");
    same("played", with([](LibraryFilter &f) { f.status = { "played" }; }), "Rpg");

    same("one genre", with([](LibraryFilter &f) { f.genres = { "Indie" }; }), "Rpg Shop");
    same("two genres", with([](LibraryFilter &f) { f.genres = { "Racing", "RPG" }; }), "Race Rpg");
    same("mode", with([](LibraryFilter &f) { f.modes = { "Split screen" }; }), "Race");
    same("platform", with([](LibraryFilter &f) { f.platforms = { "PC" }; }), "Bare Rpg Shop");
    same("library", with([](LibraryFilter &f) { f.libraries = { "Others", "Emulated" }; }), "Bare Race");

    same("across groups", with([](LibraryFilter &f) { f.genres = { "Indie" }; f.libraries = { "Epic" }; }),
         "Shop");
    same("across groups, none", with([](LibraryFilter &f) { f.genres = { "Racing" }; f.platforms = { "PC" }; }),
         "");

    same("years, both ends in", with([](LibraryFilter &f) { f.yearFrom = 2010; f.yearTo = 2015; }), "Race Rpg");
    same("from only", with([](LibraryFilter &f) { f.yearFrom = 2015; }), "Race Shop");
    same("to only", with([](LibraryFilter &f) { f.yearTo = 2014; }), "Rpg");

    const LibraryFilter f = LibraryFilter::fromMap(
        { { "sortBy", "rating" }, { "descending", true }, { "status", QStringList{ "played" } },
          { "genres", QVariantList{ "RPG" } }, { "yearFrom", 1999 } });
    check(f.sortBy == "rating" && f.descending && f.status.contains("played")
              && f.genres.contains("RPG") && f.modes.isEmpty() && f.yearFrom == 1999 && f.yearTo == 0,
          "a spec read from a map");

    const LibraryFacets facets = libraryFacets(games);
    same("genres", facets.genres.join('|'), "Indie|Racing|RPG");
    same("platforms", facets.platforms.join('|'), "PC|PS2");
    same("libraries", facets.libraries.join('|'), "Steam|Epic|Emulated|Others");
    check(facets.yearMin == 2010 && facets.yearMax == 2020, "span of years");
    check(libraryFacets({ game("X") }).yearMax == 0, "no years at all");
}

static void testFacts() {
    QTemporaryDir dir;
    const std::filesystem::path base(dir.path().toStdWString());
    const QString old = dir.filePath("Old");
    QDir().mkdir(old);
    const qint64 born = QFileInfo(old).birthTime().toSecsSinceEpoch();
    const qint64 start = QDateTime::currentSecsSinceEpoch();
    const QString oldKey = LibraryFacts::pathKey(old);
    {
        LibraryFacts facts(base);
        facts.recordInstalled({});           // a failed scan changes nothing
        facts.recordInstalled({ { oldKey, old }, { "steam:1", dir.filePath("Missing") } });
        check(facts.dateAdded(oldKey) == born && born > 0, "first scan: the folder's own date");
        check(facts.dateAdded("steam:1") == 0, "first scan: no folder date, no date");

        facts.recordOwned("steam:me", { "steam:1", "steam:2" });
        check(facts.dateAdded("steam:2") == 0, "already owned: no date");
        facts.recordOwned("steam:me", { "steam:1", "steam:2", "steam:3" });
        check(facts.dateAdded("steam:3") >= start, "bought since: dated");
        facts.recordOwned("steam:other", { "steam:4" });
        check(facts.dateAdded("steam:4") == 0, "another account's first list: no date");

        facts.setInstallSize(old, 1234);
    }
    LibraryFacts facts(base);                // read back
    check(facts.dateAdded(oldKey) == born, "date kept");
    facts.recordInstalled({ { oldKey, old }, { "steam:2", old }, { "path:new", old },
                            { "steam:1", old } });
    check(facts.dateAdded("steam:2") >= start, "installed later: dated then");
    check(facts.dateAdded("path:new") >= start, "new game: dated now, not by its folder");
    check(facts.dateAdded("steam:1") == 0, "unknown stays unknown");
    check(facts.installSize(old.toUpper()) == 1234, "size kept, whatever the case");
    check(!facts.sizeIsStale(old, 60) && facts.sizeIsStale("elsewhere", 60), "stale sizes");
    facts.forgetInstallSize(old);
    check(facts.installSize(old) == -1, "size forgotten");
}

// Unpacking can leave a ROM with the date stored in the archive.
static void testUnpackedDates() {
    QTemporaryDir dir;
    const QString unpacked = dir.filePath("unpacked.sfc");
    const QString later = dir.filePath("later.sfc");
    const auto make = [](const QString &path, const QDateTime &born) {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly) || !file.setFileTime(born, QFileDevice::FileBirthTime))
            check(false, "could not date " + path);
    };
    const qint64 folder = QFileInfo(dir.path()).birthTime().toSecsSinceEpoch();
    const QDateTime after = QDateTime::fromSecsSinceEpoch(folder + 3600);
    make(unpacked, QDateTime(QDate(1996, 12, 24), QTime(23, 32)));
    make(later, after);
    check(QFileInfo(unpacked).birthTime().date().year() == 1996, "the file has the archive's date");

    LibraryFacts facts(std::filesystem::path(dir.path().toStdWString()));
    facts.recordInstalled({ { "path:unpacked", unpacked }, { "path:later", later } });
    check(facts.dateAdded("path:unpacked") == folder, "older than its folder: the folder's date");
    check(facts.dateAdded("path:later") == after.toSecsSinceEpoch(), "newer than its folder: its own date");
}

int main() {
    testSorting();
    testFiltering();
    testFacts();
    testUnpackedDates();
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
