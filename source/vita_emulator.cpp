#include "vita_emulator.h"

#include "app_paths.h"
#include "playstation_common.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <system_error>

using emu::lower;

namespace {

constexpr const char *kSettingsFile = "vita_emulator.txt";

// param.sfo is a couple of KiB: 64 is far more than any has.
constexpr size_t kMaxSfoBytes = 64 * 1024;

std::string trim(std::string s) { return psx::trim(std::move(s)); }

// "0.2.1-4713" from the log Vita3K writes beside its exe (or in portable\):
//   [20:44:18.242] |I| [main]: Vita3K v0.2.1 4713-187b09ede
// It is among the first lines; a log can run to many megabytes after them.
std::string version_of(const fs::path &exe) {
  static const std::regex pattern(R"(Vita3K v(\d+(?:\.\d+)+)(?: (\d+))?)");
  const fs::path dir = exe.parent_path();
  for (const fs::path &log : {dir / "portable" / "vita3k.log", dir / "vita3k.log"}) {
    std::ifstream in(log);
    std::string line;
    for (int i = 0; i < 50 && std::getline(in, line); ++i) {
      std::smatch m;
      if (std::regex_search(line, m, pattern))
        return m[1].str() + (m[2].matched ? "-" + m[2].str() : std::string());
    }
  }
  return emu::version_from_path(exe);
}

// The build number counts too: "0.2.1-4713" -> "0.2.1.4713".
int compare_builds(std::string a, std::string b) {
  std::replace(a.begin(), a.end(), '-', '.');
  std::replace(b.begin(), b.end(), '-', '.');
  return emu::compare_emulator_versions(a, b);
}

// config.yml's pref-path, "" when it has none:
//   pref-path: C:\Users\Jazz\AppData\Roaming\Vita3K\Vita3K\ (or in quotes,
// where "..." writes each backslash twice).
std::string pref_path(const fs::path &config) {
  std::stringstream in(emu::read_text(config));
  std::string line;
  const std::string key = "pref-path:";
  while (std::getline(in, line)) {
    if (line.rfind(key, 0) != 0)
      continue;
    std::string v = trim(line.substr(key.size()));
    if (v.size() >= 2 && v.front() == v.back() && (v.front() == '"' || v.front() == '\'')) {
      const bool escaped = v.front() == '"';
      v = v.substr(1, v.size() - 2);
      if (escaped)
        for (size_t at = 0; (at = v.find("\\\\", at)) != std::string::npos; ++at)
          v.erase(at, 1);
    }
    return v;
  }
  return {};
}

fs::path time_xml(const VitaSettings &settings) {
  const fs::path storage = vita_storage_dir(settings);
  return storage.empty() ? fs::path() : storage / "ux0" / "user" / "time.xml";
}

// The value of name="..." in an XML tag.
std::string attribute(const std::string &tag, const std::string &name) {
  const std::string start = " " + name + "=\"";
  const size_t at = tag.find(start);
  if (at == std::string::npos)
    return {};
  const size_t from = at + start.size();
  const size_t end = tag.find('"', from);
  return end == std::string::npos ? std::string() : tag.substr(from, end - from);
}

} // namespace

// ── Settings ─────────────────────────────────────────────────────────────────

// vita_emulator.txt:
//   EMU|id|brand|version|exe
VitaSettings load_vita_settings() {
  VitaSettings settings;
  std::ifstream file(app_data_path(kSettingsFile));
  std::string line;
  while (std::getline(file, line)) {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    if (line.empty() || line[0] == '#')
      continue;
    std::vector<std::string> f;
    std::stringstream in(line);
    std::string part;
    while (std::getline(in, part, '|'))
      f.push_back(part);
    if (f.size() >= 5 && f[0] == "EMU") {
      VitaEmulator e;
      e.id = f[1];
      e.brand = f[2];
      e.version = f[3];
      e.exe = fs::u8path(f[4]);
      settings.emulator = std::move(e);
    }
  }
  return settings;
}

bool save_vita_settings(const VitaSettings &settings) {
  std::ostringstream out;
  out << "# The PS Vita emulator Vortex starts games in. Written by the launcher.\n";
  out << "# EMU|id|brand|version|exe\n";
  if (settings.emulator) {
    const VitaEmulator &e = *settings.emulator;
    out << "EMU|" << e.id << '|' << e.brand << '|' << e.version << '|' << e.exe.u8string() << '\n';
  }
  return write_file_durably(app_data_path(kSettingsFile), out.str());
}

bool identify_vita_emulator(const fs::path &exe, VitaEmulator &out) {
  if (lower(exe.extension().wstring()) != L".exe" || lower(exe.stem().wstring()) != L"vita3k")
    return false;
  out = VitaEmulator{};
  out.exe = fs::path(exe).make_preferred();
  out.version = version_of(exe);
  return true;
}

std::vector<VitaEmulator> scan_for_vita_emulators(const fs::path &root) {
  std::optional<VitaEmulator> best;
  emu::walk_files(root, 4, [&](const fs::path &path) {
    VitaEmulator found;
    if (!identify_vita_emulator(path, found))
      return;
    const int cmp = best ? compare_builds(found.version, best->version) : 1;
    if (cmp > 0 || (cmp == 0 && emu::modified(found.exe) > emu::modified(best->exe)))
      best = found;
  });
  std::vector<VitaEmulator> out;
  if (best)
    out.push_back(*best);
  return out;
}

fs::path vita_storage_dir(const VitaSettings &settings) {
  if (!settings.emulator)
    return {};
  const fs::path dir = settings.emulator->exe.parent_path();
  std::error_code ec;
  if (fs::is_directory(dir / "portable", ec))
    return dir / "portable" / "fs";
  std::string pref = pref_path(dir / "config.yml");
  while (pref.size() > 3 && (pref.back() == '\\' || pref.back() == '/'))
    pref.pop_back();
  if (!pref.empty())
    return emu::path_from_text(pref).make_preferred();
  const fs::path roaming = emu::roaming_app_data();
  return roaming.empty() ? fs::path() : roaming / "Vita3K" / "Vita3K";
}

// ── Games ────────────────────────────────────────────────────────────────────

std::string vita_clean_title(const std::string &title, const std::string &appVersion) {
  std::string out = psx::clean_title(title);

  // An update can write its version into the title: APP_VER "01.01" there is
  // "1.01".
  const std::string full = trim(appVersion);
  std::string bare = full;
  while (bare.size() > 1 && bare[0] == '0' && std::isdigit(static_cast<unsigned char>(bare[1])))
    bare.erase(0, 1);
  for (const std::string &version : {full, bare}) {
    const std::string tail = " " + version;
    if (!version.empty() && out.size() > tail.size() &&
        out.compare(out.size() - tail.size(), tail.size(), tail) == 0) {
      out = trim(out.substr(0, out.size() - tail.size()));
      break;
    }
  }
  return out;
}

bool read_vita_rom(const fs::path &folder, VitaRom &out) {
  std::error_code ec;
  if (!fs::is_regular_file(folder / "eboot.bin", ec))
    return false;
  std::ifstream in(folder / "sce_sys" / "param.sfo", std::ios::binary);
  if (!in)
    return false;
  std::string bytes(kMaxSfoBytes, '\0');
  in.read(&bytes[0], static_cast<std::streamsize>(bytes.size()));
  bytes.resize(static_cast<size_t>(in.gcount()));

  std::map<std::string, std::string> fields = psx::read_sfo(bytes);
  if (fields.empty())
    return false;
  out = VitaRom{};
  out.path = fs::path(folder).make_preferred();
  out.titleId = emu::upper_ascii(trim(fields["TITLE_ID"]));
  if (out.titleId.empty())
    out.titleId = emu::upper_ascii(folder.filename().u8string());
  const std::string version = fields["APP_VER"];
  out.name = vita_clean_title(fields["TITLE"], version);
  out.shortTitle = vita_clean_title(fields["STITLE"], version);
  if (out.name.empty())
    out.name = !out.shortTitle.empty() ? out.shortTitle : out.titleId;
  if (out.shortTitle == out.name)
    out.shortTitle.clear();
  return true;
}

std::vector<VitaRom> collect_vita_roms(const VitaSettings &settings) {
  std::vector<VitaRom> roms;
  const fs::path storage = vita_storage_dir(settings);
  if (storage.empty())
    return roms;
  std::set<std::string> ids;
  std::error_code ec;
  for (fs::directory_iterator it(storage / "ux0" / "app", ec), end; !ec && it != end;
       it.increment(ec)) {
    std::error_code typeEc;
    if (!it->is_directory(typeEc))
      continue;
    // Vita3K's own decrypted copy of a game, which it does not list either.
    const std::wstring name = it->path().filename().wstring();
    if (name.size() > 4 && name.compare(name.size() - 4, 4, L"_dec") == 0)
      continue;
    VitaRom rom;
    if (read_vita_rom(it->path(), rom) && ids.insert(rom.titleId).second)
      roms.push_back(std::move(rom));
  }
  std::sort(roms.begin(), roms.end(),
            [](const VitaRom &a, const VitaRom &b) { return a.name < b.name; });
  return roms;
}

std::wstring vita_launch_args(const fs::path &rom) {
  // The folder's name, which is what -r is matched against.
  return L"--frontend=sdl --fullscreen -r \"" + rom.filename().wstring() + L"\"";
}

// ── Playtime ─────────────────────────────────────────────────────────────────

// <time><user id="00">
//   <app last-time-used="1797952086" time-used="53">PCSE00333</app>
std::map<std::string, long long> parse_vita_playtimes(const std::string &xml) {
  std::map<std::string, long long> out;
  for (size_t at = 0; (at = xml.find("<app ", at)) != std::string::npos;) {
    const size_t close = xml.find('>', at);
    if (close == std::string::npos)
      break;
    const std::string tag = xml.substr(at, close - at);
    at = close + 1;
    if (tag.back() == '/')
      continue;
    const size_t end = xml.find('<', at);
    if (end == std::string::npos)
      break;
    const std::string id = emu::upper_ascii(trim(xml.substr(at, end - at)));
    long long seconds = 0;
    try {
      seconds = std::stoll(attribute(tag, "time-used"));
    } catch (...) {
      continue;
    }
    if (id.empty() || seconds <= 0 || seconds > emu::kMaxPlaySeconds)
      continue;
    out[id] += seconds;
  }
  return out;
}

std::map<std::string, long long> read_vita_playtimes(const VitaSettings &settings) {
  const fs::path file = time_xml(settings);
  return file.empty() ? std::map<std::string, long long>()
                      : parse_vita_playtimes(emu::read_text(file));
}

bool vita_playtimes_readable(const VitaSettings &settings) {
  const fs::path file = time_xml(settings);
  std::error_code ec;
  return !file.empty() && fs::is_regular_file(file, ec);
}

// ── Which game is running ────────────────────────────────────────────────────

std::string vita_window_title_id(const std::wstring &windowTitle) {
  // The game list and the Live Area lead with the emulator's own name.
  if (windowTitle.rfind(L"Vita3K", 0) == 0)
    return {};
  // The last "(PCSE00333)": a game's title can have brackets of its own, and
  // nothing after the id does but "(16 ms)".
  constexpr size_t kIdLength = 9;
  std::string found;
  for (size_t at = windowTitle.find(L'('); at != std::wstring::npos;
       at = windowTitle.find(L'(', at + 1)) {
    if (at + kIdLength + 1 >= windowTitle.size() || windowTitle[at + kIdLength + 1] != L')')
      continue;
    std::string id;
    for (size_t i = at + 1; i <= at + kIdLength; ++i) {
      const wchar_t c = windowTitle[i];
      if ((c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9'))
        id.push_back(static_cast<char>(c));
    }
    if (id.size() == kIdLength)
      found = id;
  }
  return found;
}

std::string vita_running_title_id(const std::vector<std::wstring> &windowTitles) {
  for (const std::wstring &title : windowTitles) {
    const std::string id = vita_window_title_id(title);
    if (!id.empty())
      return id;
  }
  return {};
}

bool is_vita_emulator_image(const std::wstring &lowerImagePath,
                            const std::vector<std::wstring> &extraExes) {
  const fs::path p(lowerImagePath);
  if (p.extension() == L".exe" && p.stem() == L"vita3k")
    return true;
  return std::find(extraExes.begin(), extraExes.end(), lowerImagePath) != extraExes.end();
}

std::vector<std::wstring> vita_emulator_images(const VitaSettings &settings) {
  std::vector<std::wstring> images;
  if (settings.emulator)
    images.push_back(lower(settings.emulator->exe.wstring()));
  return images;
}
