#pragma once

#include "steamgriddb_manager.h"

#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

// The "change image" button (ArtSwapButton.qml): swaps one game's card, hero or
// logo for another image from SteamGridDB.
//
// The first kArtSwapCap presses each download an image not used yet. After
// that, or once SteamGridDB has no more, presses loop through those downloaded
// in the order they came.
//
// What was downloaded lives in Images/<game>_img/swaps/, beside the grid, hero
// and logo folders rather than in them, since an artwork refresh replaces
// those whole. The image on show is a copy in the usual folder, so everything
// else finds it as it always has.
constexpr int kArtSwapCap = 6;

// Where the images come from: SteamGridDB, or a stand-in in the tests.
struct ArtSwapSource {
    std::function<SgdbAnswer(std::string &id, std::string &detail)> findGame;
    std::function<SgdbAnswer(const std::string &id, int page, std::vector<std::string> &urls,
                             bool &more, std::string &detail)> listImages;
    std::function<SgdbDownload(const std::string &url, const std::string &destPath,
                               std::string &detail)> download;
};
ArtSwapSource steamGridDbSource(const SgdbArtRequest &game, const std::string &slot);

struct ArtSwapResult {
    bool        changed = false; // another image is in place
    std::string message;         // for the user, when nothing changed
    std::string detail;          // for the log
};

// One press. gameDir is Images/<game>_img, slot "grid", "hero" or "logo".
// Blocking: call it off the UI thread, and once at a time per game and slot.
ArtSwapResult swapArt(const ArtSwapSource &source, const std::filesystem::path &gameDir,
                      const std::string &slot);

// Held while the files in a grid, hero or logo folder are being replaced: an
// artwork refresh and a press can land on the same folder.
std::mutex &artFolderMutex();
