#include "steamgriddb_manager.h"
#include "json_text.h"
#include "game_manager.h"
#include "steam_manager.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <winhttp.h>
#include <wincodec.h>
#include <wrl/client.h>
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#endif

using std::string;
using std::wstring;
namespace fs = std::filesystem;

// Read at runtime from analytics/.env — set STEAMGRIDDB_API_KEY there. The key
// that used to be compiled in here was committed to source control and had to
// be regenerated at steamgriddb.com; storing it outside the binary also means
// replacing it never needs a rebuild.
#include "secrets.h"
#include "vortex_log.h"

static wstring widen_ascii(const string &value) {
  wstring out;
  out.reserve(value.size());
  for (unsigned char ch : value)
    out.push_back(static_cast<wchar_t>(ch));
  return out;
}

#ifdef _WIN32
struct HInternet {
  HINTERNET h = nullptr;
  ~HInternet() {
    if (h)
      WinHttpCloseHandle(h);
  }
};
#endif

// Shared with steam_manager.cpp (owned games), declared in the header.
string https_get(const wstring &host, const wstring &path,
                        const wstring &headers) {
#ifdef _WIN32
  HInternet session;
  HInternet connect;
  HInternet request;

  session.h =
      WinHttpOpen(L"VortexLauncher/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                  WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!session.h)
    throw std::runtime_error("WinHttpOpen failed");

  connect.h =
      WinHttpConnect(session.h, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
  if (!connect.h)
    throw std::runtime_error("WinHttpConnect failed");

  request.h = WinHttpOpenRequest(
      connect.h, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
      WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
  if (!request.h)
    throw std::runtime_error("WinHttpOpenRequest failed");

  if (!headers.empty()) {
    WinHttpAddRequestHeaders(request.h, headers.c_str(), (DWORD)headers.size(),
                             WINHTTP_ADDREQ_FLAG_ADD);
  }

  BOOL ok = WinHttpSendRequest(request.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                               WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
  if (!ok)
    throw std::runtime_error("WinHttpSendRequest failed");

  if (!WinHttpReceiveResponse(request.h, nullptr))
    throw std::runtime_error("WinHttpReceiveResponse failed");

  DWORD statusCode = 0;
  DWORD statusCodeSize = sizeof(statusCode);
  WinHttpQueryHeaders(request.h,
                      WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                      WINHTTP_HEADER_NAME_BY_INDEX, &statusCode,
                      &statusCodeSize, WINHTTP_NO_HEADER_INDEX);
  if (statusCode != 200) {
    throw std::runtime_error("HTTP Error " + std::to_string(statusCode));
  }

  // A connection lost halfway is a failure, not a short answer: half an image
  // must not be kept as a whole one.
  string result;
  for (;;) {
    DWORD available = 0;
    if (!WinHttpQueryDataAvailable(request.h, &available))
      throw std::runtime_error("WinHttpQueryDataAvailable failed");
    if (available == 0)
      break;
    string chunk(available, '\0');
    DWORD read = 0;
    if (!WinHttpReadData(request.h, &chunk[0], available, &read))
      throw std::runtime_error("WinHttpReadData failed");
    chunk.resize(read);
    result += chunk;
  }
  return result;
#else
  return "{}";
#endif
}

static bool download_file(const string &url, const fs::path &dest_path) {
#ifdef _WIN32
  if (url.substr(0, 8) != "https://")
    return false;
  size_t host_end = url.find('/', 8);
  if (host_end == string::npos)
    return false;

  string host_str = url.substr(8, host_end - 8);
  string path_str = url.substr(host_end);

  wstring host = widen_ascii(host_str);
  wstring path = widen_ascii(path_str);

  try {
    string data = https_get(host, path, L"");
    if (data.empty())
      return false;

    std::ofstream out(dest_path, std::ios::binary);
    if (!out)
      return false;
    out.write(data.data(), data.size());
    return true;
  } catch (...) {
    return false;
  }
#else
  return true;
#endif
}

// SteamGridDB serves some logos at absurd sizes -- Apex Legends' is 12480x7857,
// which decodes to ~390 MB. Qt refuses anything over 256 MB, so the details
// page got an Image.Error and an empty space where the logo should be. The
// widest the logo is ever drawn is 40% of a full-screen banner, so anything
// past this edge is pure waste.
static constexpr unsigned kLogoMaxEdge = 1600;

// Scales the image at path down in place so neither side exceeds max_edge,
// keeping its container format. Only the header is read when the image is
// already small enough, so this is cheap to run over the cache every scan.
// Returns true when the file was rewritten.
static bool shrink_image_file(const fs::path &path, unsigned max_edge,
                              unsigned *old_w, unsigned *old_h,
                              unsigned *new_w, unsigned *new_h) {
#ifdef _WIN32
  using Microsoft::WRL::ComPtr;

  // The scan runs on a worker thread nobody has initialised COM on. If the
  // caller already did, as a single-threaded apartment, WIC works there too;
  // only balance the call that actually succeeded.
  const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  struct CoGuard {
    bool active;
    ~CoGuard() {
      if (active)
        CoUninitialize();
    }
  } co_guard{SUCCEEDED(co)};

  const fs::path tmp_path = path.string() + ".tmp";
  bool wrote = false;
  {
    ComPtr<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr,
                                CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))))
      return false;

    ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(factory->CreateDecoderFromFilename(
            path.wstring().c_str(), nullptr, GENERIC_READ,
            WICDecodeMetadataCacheOnDemand, &decoder)))
      return false;

    ComPtr<IWICBitmapFrameDecode> frame;
    UINT w = 0, h = 0;
    if (FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&w, &h)) ||
        w == 0 || h == 0)
      return false;
    if (w <= max_edge && h <= max_edge)
      return false;

    const double scale = static_cast<double>(max_edge) / (w > h ? w : h);
    const UINT sw = (std::max)(1u, static_cast<UINT>(w * scale + 0.5));
    const UINT sh = (std::max)(1u, static_cast<UINT>(h * scale + 0.5));

    // A logo is usually a palette PNG; convert to plain BGRA (or BGR for a
    // JPEG, which has no alpha) before scaling so transparency survives and
    // the scaler gets a format it can interpolate.
    GUID container = {};
    if (FAILED(decoder->GetContainerFormat(&container)))
      return false;
    const bool is_jpeg = container == GUID_ContainerFormatJpeg;
    WICPixelFormatGUID pixel_format =
        is_jpeg ? GUID_WICPixelFormat24bppBGR : GUID_WICPixelFormat32bppBGRA;

    ComPtr<IWICFormatConverter> converter;
    if (FAILED(factory->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(frame.Get(), pixel_format,
                                     WICBitmapDitherTypeNone, nullptr, 0.0,
                                     WICBitmapPaletteTypeCustom)))
      return false;

    // Fant is WIC's area-averaging mode, the right one for a large reduction.
    ComPtr<IWICBitmapScaler> scaler;
    if (FAILED(factory->CreateBitmapScaler(&scaler)) ||
        FAILED(scaler->Initialize(converter.Get(), sw, sh,
                                  WICBitmapInterpolationModeFant)))
      return false;

    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> out_frame;
    if (FAILED(factory->CreateStream(&stream)) ||
        FAILED(stream->InitializeFromFilename(tmp_path.wstring().c_str(),
                                              GENERIC_WRITE)) ||
        FAILED(factory->CreateEncoder(
            is_jpeg ? GUID_ContainerFormatJpeg : GUID_ContainerFormatPng,
            nullptr, &encoder)) ||
        FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) ||
        FAILED(encoder->CreateNewFrame(&out_frame, nullptr)) ||
        FAILED(out_frame->Initialize(nullptr)) ||
        FAILED(out_frame->SetSize(sw, sh)) ||
        FAILED(out_frame->SetPixelFormat(&pixel_format)) ||
        FAILED(out_frame->WriteSource(scaler.Get(), nullptr)) ||
        FAILED(out_frame->Commit()) || FAILED(encoder->Commit()))
      wrote = false;
    else
      wrote = true;

    if (old_w) *old_w = w;
    if (old_h) *old_h = h;
    if (new_w) *new_w = sw;
    if (new_h) *new_h = sh;
  } // every WIC object released here, so neither file is still held open

  std::error_code ec;
  if (!wrote) {
    fs::remove(tmp_path, ec);
    return false;
  }
  fs::rename(tmp_path, path, ec);
  if (ec) {
    fs::remove(tmp_path, ec);
    return false;
  }
  return true;
#else
  (void)path; (void)max_edge;
  (void)old_w; (void)old_h; (void)new_w; (void)new_h;
  return false;
#endif
}

// Brings an oversized logo in logo_dir down to kLogoMaxEdge, whether it was
// just downloaded or has been sitting in the cache since before this existed.
static void shrink_cached_logo(const fs::path &logo_dir, const string &name) {
  for (const char *ext : {".png", ".jpg", ".jpeg"}) {
    const fs::path file = logo_dir / (string("logo") + ext);
    std::error_code ec;
    if (!fs::exists(file, ec))
      continue;
    unsigned ow = 0, oh = 0, nw = 0, nh = 0;
    if (shrink_image_file(file, kLogoMaxEdge, &ow, &oh, &nw, &nh))
      vlog::item("SteamGridDB", name, vlog::Status::Ok,
                 "shrank logo " + std::to_string(ow) + "x" + std::to_string(oh) +
                     " -> " + std::to_string(nw) + "x" + std::to_string(nh));
    return;
  }
}

static string extract_json_value(const string &json, const string &key,
                                 bool is_number = false) {
  string search_key = "\"" + key + "\":";
  size_t pos = json.find(search_key);
  if (pos == string::npos)
    return "";
  pos += search_key.length();

  while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' ||
                               json[pos] == '\n' || json[pos] == '\r'))
    pos++;

  if (is_number) {
    size_t end = pos;
    while (end < json.size() && std::isdigit((unsigned char)json[end]))
      end++;
    return json.substr(pos, end - pos);
  } else {
    if (pos < json.size() && json[pos] == '"') {
      // Every path separator in an image URL arrives as \/ , and a \u in a game
      // name used to reach the folder this result names.
      return json_read_string(json, pos);
    }
  }
  return "";
}

// À-ÿ (UTF-8 C3 80-BF) as the ASCII a folder name spells them with: a game
// installed as "Pokemon Reborn" is "Pokémon Reborn" on SteamGridDB. × and ÷
// drop like any other punctuation.
static const char *const kLatin1Fold[64] = {
    "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",
    "d", "n", "o", "o", "o", "o", "o",  "",  "o", "u", "u", "u", "u", "y", "th", "ss",
    "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",
    "d", "n", "o", "o", "o", "o", "o",  "",  "o", "u", "u", "u", "u", "y", "th", "y"};

// A title reduced to what two spellings of it share: ASCII lowercased, accented
// Latin letters folded to theirs, every space and punctuation mark dropped, "&"
// read as "and". Other UTF-8 bytes are kept as they are, so a non-Latin title
// still has to match itself.
static string normalize_title(const string &title) {
  string out;
  for (size_t i = 0; i < title.size(); ++i) {
    const unsigned char c = static_cast<unsigned char>(title[i]);
    if (c == '&') {
      out += "and";
    } else if (c < 0x80) {
      if (std::isalnum(c))
        out += static_cast<char>(std::tolower(c));
    } else if (c == 0xC3 && i + 1 < title.size() &&
               (static_cast<unsigned char>(title[i + 1]) & 0xC0) == 0x80) {
      out += kLatin1Fold[static_cast<unsigned char>(title[i + 1]) - 0x80];
      i += 1;
    } else if (c == 0xE2 && i + 2 < title.size() &&
               static_cast<unsigned char>(title[i + 1]) == 0x84 &&
               static_cast<unsigned char>(title[i + 2]) == 0xA2) {
      i += 2; // ™
    } else if (c == 0xC2 && i + 1 < title.size() &&
               (static_cast<unsigned char>(title[i + 1]) == 0xAE ||
                static_cast<unsigned char>(title[i + 1]) == 0xA9)) {
      i += 1; // ® ©
    } else {
      out += static_cast<char>(c);
    }
  }
  return out;
}

// A title cut at each of its subtitle separators, normalized; empty when it
// has none. "The Witcher 3: Wild Hunt - GOTY" -> "thewitcher3",
// "thewitcher3wildhunt".
static std::vector<string> title_heads(const string &title) {
  std::vector<string> heads;
  for (const char *sep : {":", " - ", " â ", " (", " |"}) {
    for (size_t at = title.find(sep); at != string::npos; at = title.find(sep, at + 1)) {
      const string h = normalize_title(title.substr(0, at));
      if (!h.empty())
        heads.push_back(h);
    }
  }
  return heads;
}

// The id of the autocomplete result that is this game. The first result is
// only the closest SteamGridDB has: for a game it does not know, that is a
// shorter namesake -- "Silver Palace" came back as 1999's "Silver" and showed
// its hero and logo. So a result counts only as the title itself, the title
// with a subtitle or edition after it, or the title without its own subtitle
// -- split at a separator, so "Hades II" is not "Hades". Exact first, across
// every result. Before that comes the title with one of tags in brackets (see
// SgdbArtRequest).
static string pick_search_result(const string &resp, const string &title,
                                 const std::vector<string> &tags = {}) {
  const string want = normalize_title(title);
  if (want.empty())
    return "";
  const std::vector<string> want_heads = title_heads(title);

  struct Result {
    string id;
    string name;
    std::vector<string> heads;
  };
  std::vector<Result> results;
  const string id_key = "\"id\":";
  for (size_t pos = resp.find(id_key); pos != string::npos;
       pos = resp.find(id_key, pos + 1)) {
    size_t num = pos + id_key.size();
    while (num < resp.size() && resp[num] == ' ')
      ++num;
    size_t end = num;
    while (end < resp.size() && std::isdigit(static_cast<unsigned char>(resp[end])))
      ++end;
    if (end == num)
      continue;
    // Its name, if it comes before the next result's id.
    const size_t next = resp.find(id_key, end);
    size_t name_at = resp.find("\"name\":", end);
    string name;
    if (name_at != string::npos && (next == string::npos || name_at < next)) {
      name_at += 7;
      while (name_at < resp.size() && resp[name_at] == ' ')
        ++name_at;
      if (name_at < resp.size() && resp[name_at] == '"')
        name = json_read_string(resp, name_at);
    }
    results.push_back({resp.substr(num, end - num), normalize_title(name), title_heads(name)});
  }

  for (const string &tag : tags)
    for (const Result &r : results)
      if (r.name == want + normalize_title(tag) &&
          std::find(r.heads.begin(), r.heads.end(), want) != r.heads.end())
        return r.id;
  for (const Result &r : results)
    if (r.name == want)
      return r.id;
  for (const Result &r : results)
    if (std::find(r.heads.begin(), r.heads.end(), want) != r.heads.end())
      return r.id;
  for (const Result &r : results)
    if (std::find(want_heads.begin(), want_heads.end(), r.name) != want_heads.end())
      return r.id;
  return "";
}

static string url_encode(const string &value) {
  string escaped;
  for (char c : value) {
    if (isalnum((unsigned char)c) || c == '-' || c == '_' || c == '.' ||
        c == '~') {
      escaped += c;
    } else {
      char buf[4];
      snprintf(buf, sizeof(buf), "%%%02X", (unsigned char)c);
      escaped += buf;
    }
  }
  return escaped;
}

static bool is_dir_empty(const fs::path &p) {
  if (!fs::exists(p) || !fs::is_directory(p))
    return true;
  std::error_code ec;
  return fs::is_empty(p, ec);
}

std::string steamgriddb_image_folder_name(const std::string &game_name) {
  string safe_name = game_name;
  for (char &c : safe_name) {
    if (c == '<' || c == '>' || c == ':' || c == '"' || c == '/' ||
        c == '\\' || c == '|' || c == '?' || c == '*') {
      c = '_';
    }
  }
  return safe_name + "_img";
}

int delete_steamgriddb_images(const std::vector<std::string> &game_names,
                              const std::vector<std::string> &keep_names,
                              const std::string &images_root) {
  std::set<string> keep;
  for (const string &name : keep_names)
    keep.insert(to_lower(name));

  fs::path images_root_path(images_root);
  int deleted = 0;

  for (const string &name : game_names) {
    if (keep.count(to_lower(name)))
      continue;   // still owned by another folder or by Steam

    fs::path game_img_dir = images_root_path / steamgriddb_image_folder_name(name);
    std::error_code ec;
    if (!fs::exists(game_img_dir, ec))
      continue;

    fs::remove_all(game_img_dir, ec);
    if (ec) {
      std::cerr << "[SteamGridDB] Could not delete " << game_img_dir.string()
                << ": " << ec.message() << "\n";
    } else {
      ++deleted;
    }
  }

  return deleted;
}

// SteamGridDB genuinely has no logo or hero for some games, and no match at all
// for others. An empty folder cannot tell "nothing exists upstream" apart from
// "never fetched", so without a record those games re-query the API on every
// scan forever. Each query that comes back empty stamps the time here and the
// query is skipped until the stamp ages out, so art uploaded upstream later is
// still picked up eventually.
//
// Only empty *answers* are stamped. A network or HTTP failure throws and leaves
// the stamp untouched, so launching while offline does not write a game off.
static constexpr std::time_t kNegativeCacheSeconds = 7 * 24 * 60 * 60; // 7 days
static const char *const kStateFileName = ".sgdb_state";

struct SgdbState {
  std::time_t search = 0; // last search that matched no game
  std::time_t grid = 0;   // last query that yielded no usable grid
  std::time_t logo = 0;
  std::time_t hero = 0;
  std::time_t steam_hero = 0; // last time Steam's CDN had no library_hero.jpg
  std::time_t steam_logo = 0; // last time Steam's CDN had no logo.png
  // The Steam appid this folder's art was matched against, 0 when it was
  // matched by name. Not a timestamp, but it lives in the same file.
  long long steam_appid = 0;
  // Which title matching chose this folder's art (kTitleMatchVersion).
  int match = 0;
};

// Before 1 a title search took SteamGridDB's first result whatever its name,
// so a game it does not know got a namesake's art. A folder from then is
// checked once against pick_search_result(). 1 took "Pokémon Reborn" for a
// different game from "Pokemon Reborn", cleared its art and stamped it
// unmatched; 2 folds accents, and searches again past a stamp from before it.
static constexpr int kTitleMatchVersion = 2;

// A stamp in the future (the clock moved backwards between runs) counts as
// stale, so a bad clock cannot block a game's artwork indefinitely.
static bool attempt_is_fresh(std::time_t stamp, std::time_t now) {
  return stamp > 0 && now >= stamp && (now - stamp) < kNegativeCacheSeconds;
}

static SgdbState load_sgdb_state(const fs::path &game_img_dir) {
  SgdbState state;
  std::ifstream in(game_img_dir / kStateFileName);
  if (!in)
    return state;

  string line;
  while (std::getline(in, line)) {
    size_t eq = line.find('=');
    if (eq == string::npos)
      continue;
    string key = line.substr(0, eq);
    std::time_t value = 0;
    try {
      value = static_cast<std::time_t>(std::stoll(line.substr(eq + 1)));
    } catch (...) {
      continue; // unparsable stamp: treat as never attempted
    }

    if (key == "search")
      state.search = value;
    else if (key == "grid")
      state.grid = value;
    else if (key == "logo")
      state.logo = value;
    else if (key == "hero")
      state.hero = value;
    else if (key == "steam_hero")
      state.steam_hero = value;
    else if (key == "steam_logo")
      state.steam_logo = value;
    else if (key == "steam_appid")
      state.steam_appid = static_cast<long long>(value);
    else if (key == "match")
      state.match = static_cast<int>(value);
  }
  return state;
}

static void save_sgdb_state(const fs::path &game_img_dir,
                            const SgdbState &state) {
  std::error_code ec;
  fs::create_directories(game_img_dir, ec);
  if (ec)
    return;

  std::ofstream out(game_img_dir / kStateFileName, std::ios::trunc);
  if (!out)
    return;
  out << "search=" << static_cast<long long>(state.search) << "\n"
      << "grid=" << static_cast<long long>(state.grid) << "\n"
      << "logo=" << static_cast<long long>(state.logo) << "\n"
      << "hero=" << static_cast<long long>(state.hero) << "\n"
      << "steam_hero=" << static_cast<long long>(state.steam_hero) << "\n"
      << "steam_logo=" << static_cast<long long>(state.steam_logo) << "\n"
      << "steam_appid=" << state.steam_appid << "\n"
      << "match=" << state.match << "\n";
}

// ---------- credential probe --------------------------------------------

// Whether the last real SteamGridDB request authenticated. Optimistic until
// something says otherwise, so a launcher that has not fetched art yet does
// not report a problem it has no evidence for.
static bool s_last_auth_ok = true;

bool steamgriddb_last_auth_ok() { return s_last_auth_ok; }

CredentialCheck steamgriddb_probe_key(const std::string &api_key) {
  CredentialCheck result;

  if (api_key.empty() || api_key == "YOUR_API_KEY_HERE") {
    result.detail = "No SteamGridDB key entered.";
    return result;
  }

  const wstring headers = L"Authorization: Bearer " + widen_ascii(api_key);

  try {
    // Any real search will do; the point is the Authorization header, not the
    // answer. A game that matches nothing still returns 200 with an empty
    // list, which is a pass -- only the HTTP status is being tested.
    https_get(L"www.steamgriddb.com",
              widen_ascii("/api/v2/search/autocomplete/" + url_encode("portal")),
              headers);
  } catch (const std::exception &e) {
    const string what = e.what();
    const int status = http_status_from_error(what);
    if (status == 401 || status == 403) {
      result.rejected = true;
      result.detail = "SteamGridDB rejected this key. Copy it again from "
                      "steamgriddb.com/profile/preferences/api.";
    } else if (status == 429) {
      // Not a bad key, and telling someone to re-enter a working one would
      // send them chasing the wrong problem.
      result.detail = "SteamGridDB is rate limiting right now; the key itself "
                      "looks fine. Try again shortly.";
    } else {
      result.detail = "Could not reach SteamGridDB to check. " + what;
    }
    return result;
  }

  result.ok = true;
  result.detail = "Key accepted.";
  return result;
}

static void clear_dir_files(const fs::path &dir) {
  std::error_code ec;
  for (const auto &entry : fs::directory_iterator(dir, ec)) {
    std::error_code rm_ec;
    if (entry.is_regular_file(rm_ec))
      fs::remove(entry.path(), rm_ec);
  }
}

// SteamGridDB's id for a Steam appid, "" when it does not know the appid (a
// 404). Throws on any other failure.
static string game_id_for_steam_app(int app_id, const wstring &headers) {
  try {
    const string resp = https_get(
        L"www.steamgriddb.com",
        widen_ascii("/api/v2/games/steam/" + std::to_string(app_id)), headers);
    return extract_json_value(resp, "id", true);
  } catch (const std::exception &e) {
    if (http_status_from_error(e.what()) != 404)
      throw;
    return "";
  }
}

void ensure_steamgriddb_images(const std::vector<std::string> &game_names,
                               const std::string &images_root,
                               const SgdbProgressFn &on_progress) {
  std::vector<SgdbArtRequest> games;
  games.reserve(game_names.size());
  for (const auto &name : game_names)
    games.push_back({name, 0});
  ensure_steamgriddb_images(games, images_root, on_progress);
}

void ensure_steamgriddb_images(const std::vector<SgdbArtRequest> &games,
                               const std::string &images_root,
                               const SgdbProgressFn &on_progress) {
  const int total = static_cast<int>(games.size());
  const auto started = std::chrono::steady_clock::now();
  int n_ok = 0, n_cached = 0, n_skipped = 0, n_failed = 0;

  // Reported even when the phase does nothing, so the caller's progress
  // indicator advances to completion instead of stalling at zero.
  auto report = [&](int done, const std::string &name) {
    if (on_progress) on_progress(done, total, name);
  };

  vlog::phase("Artwork (SteamGridDB)", total);

  fs::path images_root_path(images_root);
  string api_key = get_secret("STEAMGRIDDB_API_KEY");
  if (api_key.empty() || api_key == "YOUR_API_KEY_HERE") {
    // Previously a single message and an immediate return, which on the
    // console looked identical to "there was nothing to fetch".
    s_last_auth_ok = false;
    vlog::line("SteamGridDB",
               "No API key -- set STEAMGRIDDB_API_KEY in analytics/.env. "
               "Skipping artwork for all " + std::to_string(total) + " games.");
    vlog::phase_done("Artwork (SteamGridDB)", 0.0, 0, 0, total, 0);
    report(total, "");
    return;
  }

  wstring headers = L"Authorization: Bearer " + widen_ascii(api_key);
  std::time_t now = std::time(nullptr);

  // A lookup that failed in transport, as opposed to SteamGridDB answering
  // "none".
  auto fail_lookup = [&](const std::string &name, const char *what_failed,
                         const std::exception &e) {
    ++n_failed;
    // https_get throws "HTTP Error <status>" for anything that is not a 200,
    // so e.what() says whether this is a bad API key (401), a rate limit
    // (429) or a transport error. Discarding it left every cause looking the
    // same, and a 401/403 has to be distinguishable from a game that simply
    // is not on SteamGridDB.
    const std::string what = e.what();
    const int status = http_status_from_error(what);
    if (status == 401 || status == 403)
      s_last_auth_ok = false;
    vlog::item("SteamGridDB", name, vlog::Status::Fail,
               std::string(what_failed) + " failed: " + what);
  };

  int index = 0;
  for (const SgdbArtRequest &game : games) {
    const std::string &name = game.name;
    const int app_id = game.steam_app_id > 0 ? game.steam_app_id : 0;
    report(index, name);
    ++index;

    fs::path game_img_dir = images_root_path / steamgriddb_image_folder_name(name);
    fs::path grid_dir = game_img_dir / "grid";
    fs::path logo_dir = game_img_dir / "logo";
    fs::path hero_dir = game_img_dir / "hero";

    SgdbState state = load_sgdb_state(game_img_dir);
    bool state_dirty = false;
    std::vector<std::string> downloaded;

    // An empty folder is only worth retrying once its last empty answer has
    // aged out.
    bool need_grid = is_dir_empty(grid_dir) && !attempt_is_fresh(state.grid, now);
    bool need_logo = is_dir_empty(logo_dir) && !attempt_is_fresh(state.logo, now);
    bool need_hero = is_dir_empty(hero_dir) && !attempt_is_fresh(state.hero, now);

    // Art cached before Steam games were matched by appid came from a title
    // search, which can have landed on a namesake. Checked once per folder.
    const bool has_art =
        !is_dir_empty(grid_dir) || !is_dir_empty(logo_dir) || !is_dir_empty(hero_dir);
    const bool unverified = app_id > 0 && state.steam_appid != app_id && has_art;
    // Art a title search chose by taking the first result. Checked once too.
    // Only match 0: from 1 on the art came from pick_search_result(), which the
    // first result says nothing about, and folding accents only adds matches.
    const bool recheck = unverified || (has_art && state.match < 1);

    // A logo cached before oversized ones were shrunk on download.
    if (!need_logo && !recheck)
      shrink_cached_logo(logo_dir, name);

    if (!need_grid && !need_logo && !need_hero && !recheck) {
      ++n_cached;
      vlog::item("SteamGridDB", name, vlog::Status::Cached, "artwork already present");
      continue; // Every folder either has content or was recently found empty
    }
    // A no-match stamp an older title match wrote may be a match now.
    if (!recheck && state.match >= kTitleMatchVersion && attempt_is_fresh(state.search, now)) {
      ++n_skipped;
      vlog::item("SteamGridDB", name, vlog::Status::Skipped,
                 "matched nothing recently, not re-searching");
      continue; // The game itself matched nothing recently; do not re-search
    }

    // Steam games: the appid is exactly the game installed, where a title
    // autocomplete can rank another game of the same name first. A 404 is
    // SteamGridDB not knowing the appid, which leaves the title search.
    string id_str;
    bool by_appid = false;
    if (app_id > 0) {
      try {
        id_str = game_id_for_steam_app(app_id, headers);
        by_appid = !id_str.empty();
      } catch (const std::exception &e) {
        fail_lookup(name, "appid lookup", e);
        continue; // Transport failure, not an empty answer: retry next scan
      }
    }

    // Also run for an unverified folder matched by appid: the first title
    // result reproduces the id its cached art was fetched with.
    string first_id;
    if (id_str.empty() || unverified) {
      try {
        const string resp = https_get(
            L"www.steamgriddb.com",
            widen_ascii("/api/v2/search/autocomplete/" + url_encode(name)), headers);
        first_id = extract_json_value(resp, "id", true);
        if (id_str.empty())
          id_str = pick_search_result(resp, name, game.tags);
      } catch (const std::exception &e) {
        fail_lookup(name, "search", e);
        continue; // Transport failure, not an empty answer: retry next scan
      }
    }

    if (recheck) {
      // A verified folder the appid still answers for was fetched by appid;
      // any other was fetched with the first title result.
      const bool art_by_appid = by_appid && !unverified;
      if (!art_by_appid && first_id != id_str) {
        // The cached art is another game's. Its empty-answer stamps describe
        // that game too, and the Steam hero fallback refills the hero if
        // SteamGridDB has none for the right one.
        clear_dir_files(grid_dir);
        clear_dir_files(logo_dir);
        clear_dir_files(hero_dir);
        state.grid = state.logo = state.hero = state.steam_hero = state.steam_logo = 0;
        need_grid = need_logo = need_hero = true;
        const string next =
            by_appid         ? "refetching by Steam appid " + std::to_string(app_id)
            : id_str.empty() ? string("SteamGridDB has no entry by this name")
                             : string("refetching by name");
        vlog::item("SteamGridDB", name, vlog::Status::Ok,
                   "cached art was matched by title to a different game; " + next);
      }
      if (unverified)
        state.steam_appid = app_id;
      state_dirty = true;
    }
    if (state.match < kTitleMatchVersion) {
      state.match = kTitleMatchVersion;
      state_dirty = true;
    }

    if (id_str.empty()) {
      ++n_skipped;
      vlog::item("SteamGridDB", name, vlog::Status::Skipped, "no match on SteamGridDB");
      state.search = now;
      save_sgdb_state(game_img_dir, state);
      continue;
    }
    if (state.search != 0) {
      state.search = 0; // the game exists upstream after all
      state_dirty = true;
    }
    if (app_id > 0 && state.steam_appid != app_id) {
      state.steam_appid = app_id;
      state_dirty = true;
    }

    if (!need_grid && !need_logo && !need_hero) {
      // A rechecked folder whose art turned out to be the right game's.
      save_sgdb_state(game_img_dir, state);
      shrink_cached_logo(logo_dir, name);
      ++n_cached;
      vlog::item("SteamGridDB", name, vlog::Status::Cached,
                 "artwork already present (confirmed as this game's)");
      continue;
    }

    fs::create_directories(grid_dir);
    fs::create_directories(logo_dir);
    fs::create_directories(hero_dir);

    if (need_grid) {
      string grids_path =
          "/api/v2/grids/game/" + id_str + "?dimensions=600x900";
      try {
        string grids_resp =
            https_get(L"www.steamgriddb.com",
                      widen_ascii(grids_path), headers);
        string grid_url = extract_json_value(grids_resp, "url");
        bool got_grid = false;
        if (!grid_url.empty()) {
          string ext = ".png";
          if (grid_url.find(".jpg") != string::npos)
            ext = ".jpg";
          else if (grid_url.find(".jpeg") != string::npos)
            ext = ".jpeg";

          fs::path file_path = grid_dir / ("grid" + ext);
          if (download_file(grid_url, file_path)) {
            downloaded.push_back("grid");
            got_grid = true;
          }
        }
        state.grid = got_grid ? 0 : now;
        state_dirty = true;
      } catch (const std::exception &e) {
        // Transport failure: leave the stamp alone so the next scan retries,
        // but say what happened -- silence here made a failed download look
        // identical to a game that simply has no grid art.
        vlog::item("SteamGridDB", name, vlog::Status::Fail,
                   std::string("grid download failed: ") + e.what());
      }
    }

    if (need_logo) {
      string logos_path = "/api/v2/logos/game/" + id_str;
      try {
        string logos_resp =
            https_get(L"www.steamgriddb.com",
                      widen_ascii(logos_path), headers);
        string logo_url = extract_json_value(logos_resp, "url");
        bool got_logo = false;
        if (!logo_url.empty()) {
          string ext = ".png";
          if (logo_url.find(".jpg") != string::npos)
            ext = ".jpg";
          fs::path file_path = logo_dir / ("logo" + ext);
          if (download_file(logo_url, file_path)) {
            downloaded.push_back("logo");
            got_logo = true;
            shrink_cached_logo(logo_dir, name);
          }
        }
        state.logo = got_logo ? 0 : now;
        state_dirty = true;
      } catch (const std::exception &e) {
        // Transport failure: leave the stamp alone so the next scan retries,
        // but say what happened -- silence here made a failed download look
        // identical to a game that simply has no logo art.
        vlog::item("SteamGridDB", name, vlog::Status::Fail,
                   std::string("logo download failed: ") + e.what());
      }
    }

    if (need_hero) {
      string heroes_path = "/api/v2/heroes/game/" + id_str;
      try {
        string heroes_resp =
            https_get(L"www.steamgriddb.com",
                      widen_ascii(heroes_path), headers);
        string hero_url = extract_json_value(heroes_resp, "url");
        bool got_hero = false;
        if (!hero_url.empty()) {
          string ext = ".png";
          if (hero_url.find(".jpg") != string::npos)
            ext = ".jpg";
          fs::path file_path = hero_dir / ("hero" + ext);
          if (download_file(hero_url, file_path)) {
            downloaded.push_back("hero");
            got_hero = true;
          }
        }
        state.hero = got_hero ? 0 : now;
        state_dirty = true;
      } catch (const std::exception &e) {
        // Transport failure: leave the stamp alone so the next scan retries,
        // but say what happened -- silence here made a failed download look
        // identical to a game that simply has no hero art.
        vlog::item("SteamGridDB", name, vlog::Status::Fail,
                   std::string("hero download failed: ") + e.what());
      }
    }

    if (state_dirty)
      save_sgdb_state(game_img_dir, state);

    if (downloaded.empty()) {
      ++n_skipped;
      vlog::item("SteamGridDB", name, vlog::Status::Skipped, "no usable art returned");
    } else {
      ++n_ok;
      s_last_auth_ok = true;
      std::string what;
      for (size_t i = 0; i < downloaded.size(); ++i) {
        if (i) what += " + ";
        what += downloaded[i];
      }
      vlog::item("SteamGridDB", name, vlog::Status::Ok, "downloaded " + what);
    }
  }

  report(total, "");
  const double elapsed =
      std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
  vlog::phase_done("Artwork (SteamGridDB)", elapsed, n_ok, n_cached, n_skipped, n_failed);
}

// Steam's own copy of one piece of a game's library art, from the client's
// cache; empty when it has none. Older clients kept it flat as
// "<appid>_library_600x900.jpg", newer ones under "<appid>/<content hash>/".
// files is in order of preference; the newest copy of a name wins, since an
// art update leaves the old hash folder behind.
static fs::path steam_cached_art(const fs::path &cache, int app_id,
                                 const std::vector<string> &files) {
  const string id = std::to_string(app_id);
  std::vector<fs::path> dirs{cache / id};
  std::error_code ec;
  for (fs::directory_iterator it(cache / id, ec), end; !ec && it != end; it.increment(ec))
    if (it->is_directory(ec))
      dirs.push_back(it->path());

  for (const string &file : files) {
    fs::path best;
    fs::file_time_type best_time{};
    const auto consider = [&](const fs::path &p) {
      std::error_code e;
      if (!fs::is_regular_file(p, e) || fs::file_size(p, e) == 0)
        return;
      const auto t = fs::last_write_time(p, e);
      if (!e && (best.empty() || t > best_time)) {
        best = p;
        best_time = t;
      }
    };
    consider(cache / (id + "_" + file));
    for (const fs::path &d : dirs)
      consider(d / file);
    if (!best.empty())
      return best;
  }
  return {};
}

// Fills a Steam game's still-empty grid, hero and logo from Steam's own art.
// The client has already fetched it to draw its library, and for newer apps
// it is the only portrait cover there is: their CDN files sit under a content
// hash no public API gives out, so library_600x900.jpg at the plain appid path
// 404s. SteamGridDB had nothing, or another game -- AION 2 got 2008's Aion.
static void copy_steam_cached_art(const fs::path &cache, const SteamHeroRequest &game,
                                  const fs::path &game_img_dir) {
  struct Slot {
    const char *name;
    std::vector<string> files;
  };
  const Slot slots[] = {
      {"grid", {"library_600x900.jpg", "library_capsule.jpg"}},
      {"hero", {"library_hero.jpg"}},
      {"logo", {"logo.png"}},
  };

  std::vector<string> copied;
  for (const Slot &slot : slots) {
    const fs::path dir = game_img_dir / slot.name;
    if (!is_dir_empty(dir))
      continue;
    const fs::path src = steam_cached_art(cache, game.app_id, slot.files);
    if (src.empty())
      continue;
    std::error_code ec;
    fs::create_directories(dir, ec);
    const fs::path dest = dir / (string(slot.name) + src.extension().string());

    // The cached capsule is 300x450. The same hash folder on the store CDN
    // has it at 600x900, which a card on a large screen needs.
    bool got = false;
    const string hash = src.parent_path().filename().string();
    if (src.filename() == "library_capsule.jpg" && hash != std::to_string(game.app_id)) {
      try {
        const string data = https_get(
            L"shared.steamstatic.com",
            widen_ascii("/store_item_assets/steam/apps/" + std::to_string(game.app_id) +
                        "/" + hash + "/library_capsule_2x.jpg"),
            L"");
        std::ofstream out(dest, std::ios::binary);
        if (!data.empty() && out) {
          out.write(data.data(), static_cast<std::streamsize>(data.size()));
          got = static_cast<bool>(out);
        }
      } catch (const std::exception &) {
        // Offline or no 2x: the cached capsule below is still the right game.
      }
    }
    if (!got) {
      fs::copy_file(src, dest, fs::copy_options::overwrite_existing, ec);
      got = !ec;
    }
    if (got)
      copied.push_back(slot.name);
  }
  if (copied.empty())
    return;

  // Steam's art is this appid's by construction. Recorded as verified, or the
  // next SteamGridDB pass rechecks it as a title match and clears it.
  SgdbState state = load_sgdb_state(game_img_dir);
  state.steam_appid = game.app_id;
  state.match = kTitleMatchVersion;
  save_sgdb_state(game_img_dir, state);

  string what;
  for (size_t i = 0; i < copied.size(); ++i) {
    if (i) what += " + ";
    what += copied[i];
  }
  vlog::item("Steam", game.name, vlog::Status::Ok, "used Steam's library " + what);
}

void ensure_steam_hero_fallback(const std::vector<SteamHeroRequest> &games,
                                const std::string &images_root) {
  const fs::path images_root_path(images_root);
  const std::time_t now = std::time(nullptr);
  const fs::path steam_root = steam_install_path();
  const fs::path steam_cache =
      steam_root.empty() ? fs::path() : steam_root / "appcache" / "librarycache";

  for (const SteamHeroRequest &game : games) {
    if (game.app_id <= 0 || game.name.empty())
      continue;

    const fs::path game_img_dir =
        images_root_path / steamgriddb_image_folder_name(game.name);
    if (!steam_cache.empty())
      copy_steam_cached_art(steam_cache, game, game_img_dir);
    SgdbState state = load_sgdb_state(game_img_dir);

    // One slot from the CDN, on the same paths steamArtUrl() in the bridge
    // uses for unowned picks. No key, no search: the appid is the whole
    // address. Skipped when SteamGridDB's art or Steam's cached copy is
    // already there, or when Steam had none for it recently.
    const auto fetch = [&](const char *slot, const char *file, std::time_t &stamp) {
      const fs::path dir = game_img_dir / slot;
      if (!is_dir_empty(dir) || attempt_is_fresh(stamp, now))
        return false;

      const string path = "/steam/apps/" + std::to_string(game.app_id) + "/" + file;
      string data;
      try {
        data = https_get(L"cdn.cloudflare.steamstatic.com", widen_ascii(path), L"");
      } catch (const std::exception &e) {
        // Only a 404 is Steam saying the game has none. Anything else is an
        // outage and must not write the game off for a week.
        if (http_status_from_error(e.what()) == 404) {
          stamp = now;
          save_sgdb_state(game_img_dir, state);
          vlog::item("Steam", game.name, vlog::Status::Skipped,
                     string("no library ") + slot + " on Steam");
        } else {
          vlog::item("Steam", game.name, vlog::Status::Fail,
                     string(slot) + " download failed: " + e.what());
        }
        return false;
      }
      if (data.empty())
        return false;

      std::error_code ec;
      fs::create_directories(dir, ec);
      std::ofstream out(dir / (string(slot) + fs::path(file).extension().string()),
                        std::ios::binary);
      if (!out)
        return false;
      out.write(data.data(), static_cast<std::streamsize>(data.size()));
      out.close();

      if (stamp != 0) {
        stamp = 0;
        save_sgdb_state(game_img_dir, state);
      }
      vlog::item("Steam", game.name, vlog::Status::Ok,
                 string("downloaded ") + slot + " from Steam");
      return true;
    };

    fetch("hero", "library_hero.jpg", state.steam_hero);
    // Steam's logo.png is full size; held to the same edge as SteamGridDB's.
    if (fetch("logo", "logo.png", state.steam_logo))
      shrink_cached_logo(game_img_dir / "logo", game.name);
  }
}

SgdbArtUrls steamgriddb_art_urls(const std::string &name) {
  SgdbArtUrls urls;
  if (name.empty())
    return urls;

  const string api_key = get_secret("STEAMGRIDDB_API_KEY");
  if (api_key.empty() || api_key == "YOUR_API_KEY_HERE")
    return urls; // no key is an answer, not an outage

  const wstring headers = L"Authorization: Bearer " + widen_ascii(api_key);

  // A 404 is SteamGridDB saying it has nothing; anything else -- no status at
  // all, a refused key, a rate limit, a 5xx -- says nothing about the game, so
  // the caller must be free to ask again.
  auto get = [&](const string &path, string &body) {
    try {
      body = https_get(L"www.steamgriddb.com", widen_ascii(path), headers);
      return true;
    } catch (const std::exception &e) {
      const int status = http_status_from_error(e.what());
      if (status == 401 || status == 403)
        s_last_auth_ok = false;
      if (status != 404)
        urls.reachable = false;
      return false;
    }
  };

  string search;
  if (!get("/api/v2/search/autocomplete/" + url_encode(name), search))
    return urls;
  s_last_auth_ok = true;
  const string id = pick_search_result(search, name);
  if (id.empty())
    return urls; // nothing upstream is this game, only its namesakes

  // Same three endpoints as ensure_steamgriddb_images(): the URL is the
  // whole answer here.
  string body;
  if (get("/api/v2/grids/game/" + id + "?dimensions=600x900", body))
    urls.grid = extract_json_value(body, "url");
  if (get("/api/v2/heroes/game/" + id, body))
    urls.hero = extract_json_value(body, "url");
  if (get("/api/v2/logos/game/" + id, body))
    urls.logo = extract_json_value(body, "url");
  return urls;
}

SgdbArtUrls steamgriddb_grid_url_for_steam_app(int app_id) {
  SgdbArtUrls urls;
  if (app_id <= 0)
    return urls;

  const string api_key = get_secret("STEAMGRIDDB_API_KEY");
  if (api_key.empty() || api_key == "YOUR_API_KEY_HERE")
    return urls; // no key is an answer, not an outage

  const wstring headers = L"Authorization: Bearer " + widen_ascii(api_key);

  // Keyed on the appid, not a name search: the appid is exactly the game
  // Steam owns, where an autocomplete on the title can land on a namesake.
  // 600x900 first, as everywhere else; then the other portrait sizes, which a
  // card crops to the same shape, rather than nothing.
  for (const char *dims : {"600x900", "342x482,660x930"}) {
    string body;
    try {
      body = https_get(L"www.steamgriddb.com",
                       widen_ascii("/api/v2/grids/steam/" + std::to_string(app_id) +
                                   "?dimensions=" + dims),
                       headers);
    } catch (const std::exception &e) {
      const int status = http_status_from_error(e.what());
      if (status == 401 || status == 403)
        s_last_auth_ok = false;
      if (status != 404)
        urls.reachable = false;
      return urls; // a 404 is SteamGridDB not knowing the appid at all
    }
    s_last_auth_ok = true;
    urls.grid = extract_json_value(body, "url");
    if (!urls.grid.empty())
      break;
  }
  return urls;
}

// ---------- the full image lists (ui/art_swap.cpp) ----------------------

// One API call. `body` is only filled when SteamGridDB itself answered: a 404
// is an answer with nothing in it, while a 200 that is not its JSON (a hotel's
// sign-in page) is not an answer at all.
static SgdbAnswer sgdb_call(const string &path, string &body, string &detail) {
  body.clear();
  const string api_key = get_secret("STEAMGRIDDB_API_KEY");
  if (api_key.empty() || api_key == "YOUR_API_KEY_HERE")
    return SgdbAnswer::NoKey;
  try {
    body = https_get(L"www.steamgriddb.com", widen_ascii(path),
                     L"Authorization: Bearer " + widen_ascii(api_key));
  } catch (const std::exception &e) {
    detail = e.what();
    const int status = http_status_from_error(detail);
    if (status == 404) {
      s_last_auth_ok = true;
      return SgdbAnswer::Ok;
    }
    if (status == 401 || status == 403) {
      s_last_auth_ok = false;
      return SgdbAnswer::Refused;
    }
    return SgdbAnswer::Failed;
  }
  if (body.find("\"success\":true") == string::npos) {
    body.clear();
    detail = "not a SteamGridDB answer";
    return SgdbAnswer::Failed;
  }
  s_last_auth_ok = true;
  return SgdbAnswer::Ok;
}

SgdbAnswer steamgriddb_find_game(const SgdbArtRequest &game, std::string &id,
                                 std::string &detail) {
  id.clear();
  string body;
  if (game.steam_app_id > 0) {
    const SgdbAnswer answer = sgdb_call(
        "/api/v2/games/steam/" + std::to_string(game.steam_app_id), body, detail);
    if (answer != SgdbAnswer::Ok)
      return answer;
    id = extract_json_value(body, "id", true);
    if (!id.empty())
      return answer;
  }
  const SgdbAnswer answer =
      sgdb_call("/api/v2/search/autocomplete/" + url_encode(game.name), body, detail);
  if (answer == SgdbAnswer::Ok)
    id = pick_search_result(body, game.name, game.tags);
  return answer;
}

SgdbAnswer steamgriddb_list_images(const std::string &id, const std::string &slot,
                                   int page, std::vector<std::string> &urls,
                                   bool &more, std::string &detail) {
  static constexpr int kPageSize = 50; // the API's maximum
  urls.clear();
  more = false;

  // Stills in the formats the launcher can show: it ships no WebP reader.
  // Logos come as PNG or WebP only, and asking for JPEG is an error there.
  string path;
  if (slot == "grid")
    path = "/api/v2/grids/game/" + id + "?dimensions=600x900&mimes=image/png,image/jpeg";
  else if (slot == "hero")
    path = "/api/v2/heroes/game/" + id + "?mimes=image/png,image/jpeg";
  else
    path = "/api/v2/logos/game/" + id + "?mimes=image/png";
  path += "&types=static&limit=" + std::to_string(kPageSize) +
          "&page=" + std::to_string(page);

  string body;
  const SgdbAnswer answer = sgdb_call(path, body, detail);
  if (answer != SgdbAnswer::Ok)
    return answer;

  // One "url" per image. A quote inside a string arrives escaped, so an
  // uploader's note cannot fake the key.
  const string key = "\"url\":";
  for (size_t at = body.find(key); at != string::npos; at = body.find(key, at)) {
    at += key.size();
    while (at < body.size() && body[at] == ' ')
      ++at;
    if (at < body.size() && body[at] == '"') {
      const string url = json_read_string(body, at);
      if (!url.empty())
        urls.push_back(url);
    }
  }
  const string total = extract_json_value(body, "total", true);
  more = !urls.empty() && !total.empty() && total.size() < 9 &&
         std::stoi(total) > (page + 1) * kPageSize;
  return answer;
}

SgdbDownload steamgriddb_download_image(const std::string &url, const std::string &slot,
                                        const std::string &dest_path, std::string &detail) {
  const size_t host_end = url.rfind("https://", 0) == 0 ? url.find('/', 8) : string::npos;
  if (host_end == string::npos) {
    detail = "not an https URL";
    return SgdbDownload::Gone;
  }
  string data;
  try {
    data = https_get(widen_ascii(url.substr(8, host_end - 8)),
                     widen_ascii(url.substr(host_end)), L"");
  } catch (const std::exception &e) {
    detail = e.what();
    const int status = http_status_from_error(detail);
    return status == 404 || status == 410 ? SgdbDownload::Gone : SgdbDownload::Failed;
  }
  const fs::path dest(dest_path);
  {
    std::ofstream out(dest, std::ios::binary | std::ios::trunc);
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    out.close();
    if (!out) {
      detail = "could not write " + dest_path;
      return SgdbDownload::Failed;
    }
  }
  if (slot == "logo")
    shrink_image_file(dest, kLogoMaxEdge, nullptr, nullptr, nullptr, nullptr);
  return SgdbDownload::Ok;
}
