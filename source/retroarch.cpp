#include "retroarch.h"

#include "emulator_common.h"
#include "json_text.h"

#include <regex>
#include <set>
#include <system_error>

using emu::lower;

namespace retroarch {

bool is_retroarch_exe(const fs::path &exe) {
  return lower(exe.extension().wstring()) == L".exe" &&
         lower(exe.stem().wstring()) == L"retroarch";
}

Paths paths_from(const fs::path &cfg, const fs::path &appDir) {
  const std::string text = emu::read_text(cfg);
  const fs::path base = cfg.parent_path();
  const auto resolve = [&](const char *key, const fs::path &fallback) {
    const std::string value = emu::config_value(text, key, false);
    if (value.empty() || value == "default")
      return fallback;
    if (value.size() >= 2 && value[0] == ':' && (value[1] == '\\' || value[1] == '/'))
      return appDir / fs::u8path(value.substr(2));
    return fs::u8path(value);
  };
  Paths p;
  p.cores = resolve("libretro_directory", base / "cores");
  p.playlists = resolve("playlist_directory", base / "playlists");
  p.system = resolve("system_directory", base / "system");
  p.info = resolve("libretro_info_path", base / "info");
  p.runtimeLogs = resolve("runtime_log_directory", p.playlists / "logs");
  p.history = resolve("content_history_path", p.playlists / "builtin" / "content_history.lpl");
  std::error_code ec;
  if (!fs::is_regular_file(p.history, ec) &&
      fs::is_regular_file(p.playlists / "content_history.lpl", ec))
    p.history = p.playlists / "content_history.lpl";
  return p;
}

fs::path cfg_for(const fs::path &exe) {
  std::error_code ec;
  const fs::path beside = exe.parent_path() / "retroarch.cfg";
  if (fs::is_regular_file(beside, ec))
    return beside;
  const fs::path roaming = emu::roaming_app_data();
  if (!roaming.empty() && fs::is_regular_file(roaming / "RetroArch" / "retroarch.cfg", ec))
    return roaming / "RetroArch" / "retroarch.cfg";
  return {};
}

Paths paths(const fs::path &exe) {
  const fs::path cfg = cfg_for(exe);
  if (cfg.empty()) {
    Paths p;
    p.cores = exe.parent_path() / "cores";
    p.playlists = exe.parent_path() / "playlists";
    p.system = exe.parent_path() / "system";
    p.info = exe.parent_path() / "info";
    p.runtimeLogs = p.playlists / "logs";
    p.history = p.playlists / "builtin" / "content_history.lpl";
    return p;
  }
  return paths_from(cfg, exe.parent_path());
}

std::vector<Paths> all_paths(const std::vector<fs::path> &exes) {
  std::vector<Paths> out;
  std::set<std::wstring> seen;
  for (const fs::path &exe : exes) {
    const fs::path cfg = cfg_for(exe);
    if (!seen.insert(lower((cfg.empty() ? exe : cfg).wstring())).second)
      continue;
    out.push_back(paths(exe));
  }
  const fs::path roaming = emu::roaming_app_data();
  std::error_code ec;
  if (!roaming.empty()) {
    const fs::path cfg = roaming / "RetroArch" / "retroarch.cfg";
    if (fs::is_regular_file(cfg, ec) && seen.insert(lower(cfg.wstring())).second)
      out.push_back(paths_from(cfg, cfg.parent_path()));
  }
  return out;
}

std::vector<PlaylistItem> read_playlist(const fs::path &lpl) {
  std::vector<PlaylistItem> items;
  const std::string text = emu::read_text(lpl);
  const std::string kPath = "\"path\"";
  size_t pos = text.find(kPath);
  while (pos != std::string::npos) {
    const size_t next = text.find(kPath, pos + kPath.size());
    const std::string item = text.substr(pos, next == std::string::npos ? next : next - pos);
    const auto field = [&](const std::string &name) -> std::string {
      size_t at = item.find(name);
      if (at == std::string::npos)
        return {};
      at = item.find(':', at + name.size());
      if (at == std::string::npos)
        return {};
      at = item.find('"', at);
      return at == std::string::npos ? std::string() : json_read_string(item, at);
    };
    PlaylistItem entry;
    entry.path = fs::u8path(field(kPath));
    entry.core = fs::u8path(field("\"core_path\""));
    entry.coreName = field("\"core_name\"");
    entry.dbName = field("\"db_name\"");
    if (!entry.path.empty())
      items.push_back(std::move(entry));
    pos = next;
  }
  return items;
}

std::vector<fs::path> playlist_files(const Paths &paths) {
  std::vector<fs::path> out{paths.history};
  std::error_code ec;
  for (fs::directory_iterator it(paths.playlists, ec), end; !ec && it != end; it.increment(ec))
    if (lower(it->path().extension().wstring()) == L".lpl")
      out.push_back(it->path());
  return out;
}

namespace {

// "H:MM:SS" (hours past 99 are just more digits) -> seconds; -1 when not one.
long long runtime_seconds(const std::string &text) {
  static const std::regex pattern(R"(^(\d+):(\d+):(\d+)$)");
  std::smatch m;
  if (!std::regex_match(text, m, pattern))
    return -1;
  return (std::stoll(m[1].str()) * 60 + std::stoll(m[2].str())) * 60 + std::stoll(m[3].str());
}

} // namespace

std::map<std::string, long long> read_runtime_logs(const fs::path &dir) {
  std::map<std::string, long long> out;
  std::error_code ec;
  for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
    if (lower(it->path().extension().wstring()) != L".lrtl")
      continue;
    const std::string text = emu::read_text(it->path());
    size_t at = text.find("\"runtime\"");
    if (at == std::string::npos)
      continue;
    at = text.find(':', at);
    at = at == std::string::npos ? at : text.find('"', at);
    if (at == std::string::npos)
      continue;
    const long long seconds = runtime_seconds(json_read_string(text, at));
    if (seconds <= 0 || seconds > emu::kMaxPlaySeconds)
      continue;
    out[fs::path(lower(it->path().stem().wstring())).u8string()] = seconds;
  }
  return out;
}

bool title_runs_core(const std::wstring &lowerTitle, const std::string &coreName) {
  static const std::wstring kPrefix = L"retroarch ";
  if (lowerTitle.compare(0, kPrefix.size(), kPrefix) != 0)
    return false;
  const std::wstring name = lower(emu::widen(coreName));
  const size_t at = kPrefix.size();
  return lowerTitle.compare(at, name.size(), name) == 0 &&
         (lowerTitle.size() == at + name.size() || lowerTitle[at + name.size()] == L' ');
}

} // namespace retroarch
