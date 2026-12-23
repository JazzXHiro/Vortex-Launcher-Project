#include "dolphin_common.h"

#include "playstation_common.h"

#include <algorithm>
#include <cctype>
#include <mutex>
#include <set>
#include <sstream>
#include <system_error>

using emu::lower;
using emu::lower_ascii;
using emu::upper_ascii;

namespace dolphin {

bool is_game_id(const std::string &s) {
  if (s.size() != 6)
    return false;
  for (char c : s)
    if (!(std::isupper(static_cast<unsigned char>(c)) || std::isdigit(static_cast<unsigned char>(c))))
      return false;
  return true;
}

std::string bracketed_id(const fs::path &rom) {
  const std::string stem = rom.stem().u8string();
  size_t pos = 0;
  while ((pos = stem.find('[', pos)) != std::string::npos) {
    const size_t end = stem.find(']', pos);
    if (end == std::string::npos)
      break;
    const std::string inside = upper_ascii(stem.substr(pos + 1, end - pos - 1));
    if (is_game_id(inside))
      return inside;
    pos = end;
  }
  return {};
}

std::string title_game_id(const std::wstring &title) {
  for (size_t pos = title.find(L'('); pos != std::wstring::npos; pos = title.find(L'(', pos + 1)) {
    if (pos + 7 >= title.size() || title[pos + 7] != L')')
      continue;
    std::string id;
    for (size_t i = pos + 1; i < pos + 7; ++i)
      id += title[i] < 128 ? static_cast<char>(title[i]) : '?';
    if (is_game_id(id))
      return id;
  }
  return {};
}

bool is_dolphin_stem(const std::wstring &stemLower) {
  return stemLower == L"dolphin";
}

std::vector<fs::path> data_dirs(const std::vector<fs::path> &dolphinExes) {
  std::vector<fs::path> out;
  std::set<std::wstring> seen;
  std::error_code ec;
  const auto add = [&](const fs::path &dir) {
    if (!dir.empty() && fs::is_directory(dir, ec) && seen.insert(lower(dir.wstring())).second)
      out.push_back(dir);
  };
  for (const fs::path &exe : dolphinExes) {
    const fs::path dir = exe.parent_path();
    if (fs::is_regular_file(dir / "portable.txt", ec))
      add(dir / "User");
  }
  const fs::path docs = psx::documents_folder();
  if (!docs.empty())
    add(docs / "Dolphin Emulator");
  const fs::path roaming = emu::roaming_app_data();
  if (!roaming.empty())
    add(roaming / "Dolphin Emulator");
  return out;
}

namespace {

void read_iso_paths(const fs::path &ini, std::vector<emu::RomDir> &dirs) {
  const std::string text = emu::read_text(ini);
  if (text.empty())
    return;
  const bool deep = lower_ascii(emu::config_value(text, "RecursiveISOPaths", false)) == "true";
  int count = 0;
  try {
    count = std::stoi(emu::config_value(text, "ISOPaths", false));
  } catch (...) {
    count = 0;
  }
  // A missing count still reads the first few, in case it was hand-edited out.
  for (int i = 0; i < std::max(count, 8); ++i) {
    const std::string path = emu::config_value(text, "ISOPath" + std::to_string(i), false);
    if (!path.empty())
      emu::add_rom_dir(dirs, fs::u8path(path), deep, "Dolphin");
  }
}

// Sys\wiitdb-en.txt: a "TITLES = ..." line, then "<id> = <name>" lines.
std::map<std::string, std::string> parse_titles(const fs::path &file) {
  std::map<std::string, std::string> out;
  std::istringstream in(emu::read_text(file));
  std::string line;
  while (std::getline(in, line)) {
    const size_t eq = line.find(" = ");
    if (eq == std::string::npos)
      continue;
    std::string name = line.substr(eq + 3);
    if (!name.empty() && name.back() == '\r')
      name.pop_back();
    const std::string id = line.substr(0, eq);
    if (!id.empty() && id != "TITLES" && !name.empty())
      out[upper_ascii(id)] = name;
  }
  return out;
}

std::mutex g_cacheMutex;
std::map<std::wstring, psx::FileCache<std::map<std::string, std::string>>> g_titles;

void read_time_played_file(const fs::path &ini, std::map<std::string, long long> &out) {
  std::istringstream in(emu::read_text(ini));
  std::string line;
  while (std::getline(in, line)) {
    const size_t eq = line.find('=');
    if (eq == std::string::npos)
      continue;
    const std::string id = upper_ascii(psx::trim(line.substr(0, eq)));
    const std::string value = psx::trim(line.substr(eq + 1));
    if (!is_game_id(id) || value.empty())
      continue;
    unsigned long long ms = 0;
    try {
      ms = std::stoull(value, nullptr, 0);
    } catch (...) {
      continue;
    }
    const long long seconds = static_cast<long long>(ms / 1000);
    if (seconds <= 0 || seconds > emu::kMaxPlaySeconds)
      continue;
    long long &have = out[id];
    have = std::max(have, seconds);
  }
}

} // namespace

void add_iso_paths(const std::vector<fs::path> &dolphinExes, std::vector<emu::RomDir> &dirs) {
  for (const fs::path &data : data_dirs(dolphinExes))
    read_iso_paths(data / "Config" / "Dolphin.ini", dirs);
}

std::string title_for_id(const std::vector<fs::path> &dolphinExes, const std::string &gameId) {
  if (gameId.empty())
    return {};
  std::lock_guard<std::mutex> lock(g_cacheMutex);
  for (const fs::path &exe : dolphinExes) {
    const auto &titles =
        psx::cached_file(g_titles, exe.parent_path() / "Sys" / "wiitdb-en.txt", parse_titles);
    auto it = titles.find(gameId);
    if (it == titles.end())
      it = titles.find(gameId.substr(0, 4));
    if (it != titles.end())
      return it->second;
  }
  return {};
}

std::map<std::string, long long> read_time_played(const std::vector<fs::path> &dolphinExes) {
  std::map<std::string, long long> out;
  for (const fs::path &data : data_dirs(dolphinExes))
    read_time_played_file(data / "Config" / "TimePlayed.ini", out);
  return out;
}

std::wstring launch_args(const fs::path &rom) {
  // Dolphin asks "stop the current emulation?" on a close, and that prompt sits
  // behind its fullscreen window where nobody sees it: off, Quit closes it.
  return L"-b -C Dolphin.Display.Fullscreen=True -C Dolphin.Interface.ConfirmStop=False -e \"" +
         rom.wstring() + L"\"";
}

} // namespace dolphin
