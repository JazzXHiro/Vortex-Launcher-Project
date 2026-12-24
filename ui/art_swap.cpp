#include "art_swap.h"

#include <QByteArray>
#include <QCryptographicHash>
#include <QFile>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QString>

#include <algorithm>
#include <chrono>
#include <set>
#include <thread>

namespace fs = std::filesystem;

namespace {

// In the order findImagePath() (vortex_bridge.cpp) tries them.
const char *const kExtensions[] = { ".jpg", ".png", ".jpeg" };

QString qpath(const fs::path &path) { return QString::fromStdWString(path.wstring()); }

std::string hashOf(const fs::path &path) {
    QFile file(qpath(path));
    QCryptographicHash hash(QCryptographicHash::Sha1);
    if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file))
        return {};
    return hash.result().toHex().toStdString();
}

struct Image {
    std::string url;
    std::string file;   // its name in swaps/
    std::string hash;
};

// swaps/<slot>.json
struct State {
    std::vector<Image> images;       // downloaded by presses, at most kArtSwapCap
    std::set<std::string> skipped;   // URLs never to use: the game's own image, a
                                     // copy of one we have, or one that is gone
    std::set<std::string> originals; // hashes of images shown that no press put there
    bool ranOut = false;             // SteamGridDB has no more: images.size() is the cap

    bool hasHash(const std::string &hash) const {
        return std::any_of(images.begin(), images.end(),
                           [&](const Image &i) { return i.hash == hash; });
    }
    bool hasUrl(const std::string &url) const {
        return skipped.count(url) > 0
            || std::any_of(images.begin(), images.end(),
                           [&](const Image &i) { return i.url == url; });
    }
    bool hasFile(const std::string &file) const {
        return std::any_of(images.begin(), images.end(),
                           [&](const Image &i) { return i.file == file; });
    }
};

State loadState(const fs::path &swapsDir, const std::string &slot) {
    State state;
    QFile file(qpath(swapsDir / (slot + ".json")));
    if (!file.open(QIODevice::ReadOnly))
        return state;
    const QJsonObject json = QJsonDocument::fromJson(file.readAll()).object();
    state.ranOut = json.value("ranOut").toBool();
    for (const QJsonValue &v : json.value("skipped").toArray())
        state.skipped.insert(v.toString().toStdString());
    for (const QJsonValue &v : json.value("originals").toArray())
        state.originals.insert(v.toString().toStdString());
    for (const QJsonValue &v : json.value("images").toArray()) {
        const QJsonObject o = v.toObject();
        Image image{ o.value("url").toString().toStdString(),
                     o.value("file").toString().toStdString(),
                     o.value("hash").toString().toStdString() };
        std::error_code ec;
        if (!image.file.empty() && fs::is_regular_file(swapsDir / image.file, ec))
            state.images.push_back(std::move(image));
        else
            state.ranOut = false;   // deleted by hand: it can be fetched again
    }
    return state;
}

bool saveState(const fs::path &swapsDir, const std::string &slot, const State &state) {
    QJsonArray images, skipped, originals;
    for (const Image &i : state.images)
        images.append(QJsonObject{ { "url", QString::fromStdString(i.url) },
                                   { "file", QString::fromStdString(i.file) },
                                   { "hash", QString::fromStdString(i.hash) } });
    for (const std::string &url : state.skipped)
        skipped.append(QString::fromStdString(url));
    for (const std::string &hash : state.originals)
        originals.append(QString::fromStdString(hash));

    std::error_code ec;
    fs::create_directories(swapsDir, ec);
    QSaveFile file(qpath(swapsDir / (slot + ".json")));
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(QJsonDocument(QJsonObject{ { "images", images },
                                          { "skipped", skipped },
                                          { "originals", originals },
                                          { "ranOut", state.ranOut } }).toJson());
    return file.commit();
}

// The image on show, empty when there is none.
fs::path liveFile(const fs::path &gameDir, const std::string &slot) {
    for (const char *ext : kExtensions) {
        const fs::path path = gameDir / slot / (slot + ext);
        std::error_code ec;
        if (fs::exists(path, ec))
            return path;
    }
    return {};
}

// The launcher may be reading the file this moment, which on Windows holds
// off a rename or a delete.
bool retried(const std::function<bool()> &attempt) {
    for (int i = 0; i < 20; ++i) {
        if (attempt())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    return false;
}

// Puts a copy of `from` on show, leaving no file of another extension behind
// that would win over it. The old image is only given up once the copy is made.
bool install(const fs::path &from, const fs::path &gameDir, const std::string &slot) {
    std::lock_guard<std::mutex> lock(artFolderMutex());
    const fs::path dir  = gameDir / slot;
    const fs::path to   = dir / (slot + from.extension().string());
    const fs::path temp = from.parent_path() / (slot + ".installing");
    std::error_code ec;
    fs::create_directories(dir, ec);
    fs::copy_file(from, temp, fs::copy_options::overwrite_existing, ec);
    if (ec)
        return false;

    const bool replacing = fs::exists(to, ec);
    if (!retried([&] { std::error_code e; fs::rename(temp, to, e); return !e; })) {
        fs::remove(temp, ec);
        return false;
    }
    for (const char *ext : kExtensions) {
        const fs::path other = dir / (slot + ext);
        if (other == to)
            continue;
        if (!retried([&] { std::error_code e; fs::remove(other, e); return !e; })) {
            if (!replacing)
                fs::remove(to, ec);
            return false;
        }
    }
    return true;
}

// ".jpg" or ".png" by what the file really is, "" when it is no image the
// launcher can draw.
std::string imageExtension(const fs::path &path) {
    QImageReader reader(qpath(path));
    reader.setDecideFormatFromContent(true);
    const QByteArray format = reader.format();
    if (reader.read().isNull())
        return {};
    return format == "png" ? ".png" : format == "jpeg" ? ".jpg" : "";
}

std::string answerMessage(SgdbAnswer answer) {
    switch (answer) {
    case SgdbAnswer::NoKey:   return "No SteamGridDB key is set";
    case SgdbAnswer::Refused: return "SteamGridDB refused the key";
    default:                  return "Couldn't reach SteamGridDB";
    }
}

} // namespace

std::mutex &artFolderMutex() {
    static std::mutex mutex;
    return mutex;
}

ArtSwapSource steamGridDbSource(const SgdbArtRequest &game, const std::string &slot) {
    return {
        [game](std::string &id, std::string &detail) {
            return steamgriddb_find_game(game, id, detail);
        },
        [slot](const std::string &id, int page, std::vector<std::string> &urls, bool &more,
               std::string &detail) {
            return steamgriddb_list_images(id, slot, page, urls, more, detail);
        },
        [slot](const std::string &url, const std::string &destPath, std::string &detail) {
            return steamgriddb_download_image(url, slot, destPath, detail);
        }
    };
}

ArtSwapResult swapArt(const ArtSwapSource &source, const fs::path &gameDir,
                      const std::string &slot) {
    const fs::path swapsDir = gameDir / "swaps";
    State state = loadState(swapsDir, slot);
    ArtSwapResult result;

    // Whatever is on show that no press put there -- the game's own image, or
    // a later artwork refresh's -- is remembered, so that it is never counted
    // or offered as something new.
    const fs::path live = liveFile(gameDir, slot);
    const std::string shown = live.empty() ? std::string() : hashOf(live);
    if (!shown.empty() && !state.hasHash(shown))
        state.originals.insert(shown);

    const auto fail = [&](const std::string &message, const std::string &detail) {
        saveState(swapsDir, slot, state);
        result.message = message;
        result.detail  = detail;
        return result;
    };

    if (!state.ranOut && static_cast<int>(state.images.size()) < kArtSwapCap) {
        std::string id, detail;
        SgdbAnswer answer = source.findGame(id, detail);
        if (answer != SgdbAnswer::Ok)
            return fail(answerMessage(answer), "game lookup: " + detail);

        std::error_code ec;
        fs::create_directories(swapsDir, ec);
        const fs::path temp = swapsDir / (slot + ".download");

        bool more = !id.empty();
        for (int page = 0; more; ++page) {
            std::vector<std::string> urls;
            answer = source.listImages(id, page, urls, more, detail);
            if (answer != SgdbAnswer::Ok)
                return fail(answerMessage(answer), "image list: " + detail);

            for (const std::string &url : urls) {
                if (state.hasUrl(url))
                    continue;
                const SgdbDownload got = source.download(url, temp.string(), detail);
                if (got == SgdbDownload::Failed) {
                    fs::remove(temp, ec);
                    return fail("Couldn't download the image", url + ": " + detail);
                }
                const std::string ext =
                    got == SgdbDownload::Ok ? imageExtension(temp) : std::string();
                const std::string hash = ext.empty() ? std::string() : hashOf(temp);
                if (hash.empty() || state.hasHash(hash) || state.originals.count(hash)) {
                    fs::remove(temp, ec);
                    state.skipped.insert(url);
                    continue;
                }

                int number = 1;
                while (state.hasFile(slot + "_" + std::to_string(number) + ".jpg")
                       || state.hasFile(slot + "_" + std::to_string(number) + ".png"))
                    ++number;
                const std::string file = slot + "_" + std::to_string(number) + ext;
                fs::rename(temp, swapsDir / file, ec);
                if (ec) {
                    const std::string why = ec.message();
                    fs::remove(temp, ec);
                    return fail("Couldn't save the image", file + ": " + why);
                }
                // Recorded before it goes on show: shown but unrecorded, the
                // next press would take it for the game's own image.
                state.images.push_back({ url, file, hash });
                if (!saveState(swapsDir, slot, state) || !install(swapsDir / file, gameDir, slot)) {
                    state.images.pop_back();
                    fs::remove(swapsDir / file, ec);
                    return fail("Couldn't save the image", file);
                }
                result.changed = true;
                result.detail  = "downloaded " + std::to_string(state.images.size()) + " of "
                                 + std::to_string(kArtSwapCap) + ", " + url;
                return result;
            }
        }
        // Every page answered, and nothing on them is new.
        state.ranOut = true;
    }

    // The one after the image on show, or the first when that is not one of
    // them, as after an artwork refresh.
    const size_t count = state.images.size();
    size_t next = 0;
    for (size_t i = 0; i < count; ++i)
        if (state.images[i].hash == shown)
            next = (i + 1) % count;
    if (count == 0 || state.images[next].hash == shown)
        return fail("No other images on SteamGridDB",
                    "nothing to switch to, cap " + std::to_string(count));

    saveState(swapsDir, slot, state);
    const Image &pick = state.images[next];
    if (!install(swapsDir / pick.file, gameDir, slot))
        return fail("Couldn't save the image", pick.file);
    result.changed = true;
    result.detail  = "looped to " + pick.file + ", " + std::to_string(next + 1) + " of "
                     + std::to_string(count)
                     + (state.ranOut ? " (all SteamGridDB has)" : "");
    return result;
}
