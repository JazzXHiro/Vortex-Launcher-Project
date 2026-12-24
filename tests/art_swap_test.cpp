// The "change image" button's rules (ui/art_swap.cpp), on made-up images in a
// temporary folder; nothing reaches the network.
// Build with -DVORTEX_BUILD_TESTS=ON, run VortexArtSwapTest.exe.

#include "art_swap.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QTemporaryDir>

#include <cstdio>
#include <set>
#include <vector>

namespace fs = std::filesystem;

static int g_failed = 0;
static int g_checks = 0;

static void check(bool ok, const char *what) {
    ++g_checks;
    if (!ok) {
        ++g_failed;
        std::printf("FAIL  %s\n", what);
    }
}

// Image n: a flat colour of its own, so every one has different bytes.
static void writeImage(int n, const fs::path &path, const char *format) {
    QImage image(20, 30, QImage::Format_RGB32);
    image.fill(qRgb(n * 20 % 256, 255 - n * 20 % 256, n * 7 % 256));
    image.save(QString::fromStdWString(path.wstring()), format);
}

static QByteArray bytes(const fs::path &path) {
    QFile f(QString::fromStdWString(path.wstring()));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// A SteamGridDB holding images 1..count, pageSize to a page. An odd one is a
// PNG, an even one a JPEG, so the extension changes from press to press.
struct FakeSite {
    int count = 0;
    int pageSize = 50;
    bool known = true;
    SgdbAnswer answer = SgdbAnswer::Ok;
    SgdbDownload download = SgdbDownload::Ok;
    std::set<int> gone, broken;
    int calls = 0;
    int downloads = 0;

    static const char *format(int n) { return n % 2 ? "png" : "jpg"; }

    ArtSwapSource source() {
        return {
            [this](std::string &id, std::string &) {
                ++calls;
                id = known ? "1" : "";
                return answer;
            },
            [this](const std::string &, int page, std::vector<std::string> &urls, bool &more,
                   std::string &) {
                ++calls;
                for (int n = page * pageSize + 1; n <= count && n <= (page + 1) * pageSize; ++n)
                    urls.push_back("https://x/" + std::to_string(n));
                more = (page + 1) * pageSize < count;
                return answer;
            },
            [this](const std::string &url, const std::string &dest, std::string &) {
                ++calls;
                if (download != SgdbDownload::Ok) return download;
                const int n = std::stoi(url.substr(10));
                if (gone.count(n)) return SgdbDownload::Gone;
                ++downloads;
                if (broken.count(n)) {
                    QFile f(QString::fromStdString(dest));
                    if (!f.open(QIODevice::WriteOnly)) return SgdbDownload::Failed;
                    f.write("not an image");
                } else {
                    writeImage(n, dest, format(n));
                }
                return SgdbDownload::Ok;
            }
        };
    }
};

struct Game {
    QTemporaryDir temp;
    fs::path dir;
    explicit Game(int original = 0) {
        dir = fs::path(temp.path().toStdWString()) / "Game_img";
        if (original) show(original);
    }
    // What the scan or an artwork refresh puts in the slot.
    void show(int n) {
        fs::remove_all(dir / "grid");
        fs::create_directories(dir / "grid");
        writeImage(n, dir / "grid" / (std::string("grid.") + FakeSite::format(n)),
                   FakeSite::format(n));
    }
    QByteArray shown() const {
        QByteArray found;
        int files = 0;
        for (const char *ext : { ".jpg", ".png", ".jpeg" })
            if (fs::exists(dir / "grid" / (std::string("grid") + ext))) {
                ++files;
                found = bytes(dir / "grid" / (std::string("grid") + ext));
            }
        check(files <= 1, "one file on show, whatever its extension");
        return found;
    }
    ArtSwapResult press(FakeSite &site) { return swapArt(site.source(), dir, "grid"); }
};

static void testSixThenLoop() {
    FakeSite site;
    site.count = 20;
    site.pageSize = 3;
    Game game(1);   // SteamGridDB's first image, as a scan fetches it
    const QByteArray original = game.shown();
    std::set<QByteArray> seen;
    std::vector<QByteArray> order;
    for (int i = 0; i < kArtSwapCap; ++i) {
        const QByteArray before = game.shown();
        check(game.press(site).changed, "a press under the cap changes the image");
        check(game.shown() != before && game.shown() != original, "each fetch shows something new");
        check(seen.insert(game.shown()).second, "no image is fetched twice");
        order.push_back(game.shown());
    }
    const int calls = site.calls;
    for (int i = 0; i < 3 * kArtSwapCap; ++i) {
        check(game.press(site).changed, "a press at the cap changes the image");
        check(game.shown() == order[i % kArtSwapCap], "the six loop in the order they came");
    }
    check(site.calls == calls, "nothing asked of SteamGridDB past the cap");
}

static void testOriginalFurtherDown() {
    // SteamGridDB's order has changed since the game's own image was fetched.
    FakeSite site;
    site.count = 4;
    Game game(3);
    const QByteArray original = game.shown();
    for (int i = 0; i < 30; ++i) {
        game.press(site);
        check(game.shown() != original, "the game's own image is never offered");
    }
}

static void testRunsOut() {
    FakeSite site;
    site.count = 4;
    Game game(1);
    std::vector<QByteArray> order;
    for (int i = 0; i < 3; ++i) {
        check(game.press(site).changed, "three to fetch");
        order.push_back(game.shown());
    }
    check(game.press(site).changed && game.shown() == order[0], "running out goes back to the first");
    const int calls = site.calls;
    site.count = 20;
    for (int i = 1; i < 10; ++i) {
        game.press(site);
        check(game.shown() == order[i % 3], "the three loop in the order they came");
    }
    check(site.calls == calls, "the lower cap is kept");
}

static void testNothingToSwitchTo() {
    FakeSite site;
    site.count = 1;
    Game none(1);
    const QByteArray original = none.shown();
    ArtSwapResult r = none.press(site);
    check(!r.changed && !r.message.empty() && none.shown() == original, "cap 0 keeps the image");

    site.count = 2;
    Game one(1);
    check(one.press(site).changed, "the only other image");
    const QByteArray only = one.shown();
    r = one.press(site);
    check(!r.changed && !r.message.empty() && one.shown() == only, "cap 1 keeps the image");

    site.known = false;
    Game unknown(1);
    check(!unknown.press(site).changed, "a game SteamGridDB does not know");
    const int calls = site.calls;
    unknown.press(site);
    check(site.calls == calls, "and is not asked about again");
}

static void testFailuresLeaveTheCap() {
    FakeSite site;
    site.count = 20;
    Game game(1);
    game.press(site);
    const QByteArray before = game.shown();
    for (const SgdbAnswer bad : { SgdbAnswer::Failed, SgdbAnswer::Refused, SgdbAnswer::NoKey }) {
        site.answer = bad;
        const ArtSwapResult r = game.press(site);
        check(!r.changed && !r.message.empty() && game.shown() == before, "no answer keeps the image");
    }
    site.answer = SgdbAnswer::Ok;
    site.download = SgdbDownload::Failed;
    check(!game.press(site).changed && game.shown() == before, "a failed download keeps the image");
    site.download = SgdbDownload::Ok;
    for (int i = 1; i < kArtSwapCap; ++i) game.press(site);
    check(site.downloads == kArtSwapCap + 1, "all six still come (and the game's own, skipped)");
}

static void testBadImagesAreSkipped() {
    FakeSite site;
    site.count = 5;
    site.gone = { 2 };
    site.broken = { 3 };
    Game game(1);
    check(game.press(site).changed && game.press(site).changed, "goes past a dead link and a bad file");
    const int calls = site.calls;
    check(game.press(site).changed, "then out of images");
    game.press(site);
    check(site.calls == calls + 2, "out after one more look");
}

static void testRefreshKeepsTheSet() {
    FakeSite site;
    site.count = 20;
    Game game(1);
    std::vector<QByteArray> order;
    for (int i = 0; i < kArtSwapCap; ++i) {
        game.press(site);
        order.push_back(game.shown());
    }
    game.press(site);
    game.press(site);
    game.show(15);   // an artwork refresh replaces the slot folder
    const int calls = site.calls;
    for (int i = 0; i < 20; ++i) {
        check(game.press(site).changed && game.shown() == order[i % kArtSwapCap],
              "back to the downloaded set, from its first");
    }
    check(site.calls == calls, "without fetching again");
}

static void testNoImageYet() {
    FakeSite site;
    site.count = 3;
    Game game;
    check(game.press(site).changed && !game.shown().isEmpty(), "a slot with no image gets one");
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    testSixThenLoop();
    testOriginalFurtherDown();
    testRunsOut();
    testNothingToSwitchTo();
    testFailuresLeaveTheCap();
    testBadImagesAreSkipped();
    testRefreshKeepsTheSet();
    testNoImageYet();
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
