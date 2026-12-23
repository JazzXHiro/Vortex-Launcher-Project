#include "mesen.h"

#include "emulator_common.h"
#include "json_text.h"
#include "playstation_common.h"

#include <system_error>

using emu::lower;
using emu::lower_ascii;

namespace mesen {

namespace {

bool is_patch_extension(const fs::path &p) {
  const std::string ext = lower_ascii(p.extension().u8string());
  return ext == ".ips" || ext == ".bps" || ext == ".ups";
}

} // namespace

bool is_mesen_stem(const std::wstring &stemLower) { return stemLower == L"mesen"; }

std::vector<fs::path> settings_candidates(const fs::path &exe) {
  std::vector<fs::path> out;
  if (!exe.empty())
    out.push_back(exe.parent_path() / "settings.json");
  const fs::path docs = psx::documents_folder();
  if (!docs.empty()) {
    out.push_back(docs / "MesenCE" / "settings.json");
    out.push_back(docs / "Mesen2" / "settings.json");
  }
  return out;
}

fs::path settings_for(const fs::path &exe) {
  std::error_code ec;
  for (const fs::path &cfg : settings_candidates(exe))
    if (fs::is_regular_file(cfg, ec))
      return cfg;
  return {};
}

std::vector<fs::path> read_recent(const fs::path &cfg) {
  std::vector<fs::path> out;
  if (cfg.empty())
    return out;
  const std::string text = emu::read_text(cfg);
  // "RecentFiles": { "Items": [ { "RomFile": { "Path": ... } } ], "Shaders": [...] }
  size_t at = text.find("\"RecentFiles\"");
  if (at == std::string::npos)
    return out;
  at = text.find("\"Items\"", at);
  if (at == std::string::npos)
    return out;
  at = text.find('[', at);
  if (at == std::string::npos)
    return out;
  int depth = 0;
  for (; at < text.size(); ++at) {
    const char c = text[at];
    if (c == '{' || c == '[') {
      ++depth;
    } else if (c == '}' || c == ']') {
      if (--depth == 0)
        break;
    } else if (c == '"') {
      const std::string value = json_read_string(text, at);
      const fs::path p = fs::u8path(value);
      if (p.is_absolute() && p.has_extension() && !is_patch_extension(p))
        out.push_back(p);
    }
  }
  return out;
}

std::wstring loaded_rom(const fs::path &exe, unsigned long long created) {
  const fs::path cfg = settings_for(exe);
  return emu::newest_rom(cfg, created, [cfg]() {
    const std::vector<fs::path> recent = read_recent(cfg);
    return recent.empty() ? std::wstring() : emu::tidy_rom(recent.front());
  });
}

std::wstring command_line_file(const std::wstring &commandLine) {
  const std::vector<std::wstring> args = emu::command_line_args(commandLine);
  for (size_t i = args.size(); i-- > 1;) {
    if (args[i].empty() || args[i][0] == L'-')
      continue;
    const fs::path p(args[i]);
    if (!p.has_extension() || lower(p.extension().wstring()) == L".exe")
      continue;
    return emu::tidy_rom(p);
  }
  return {};
}

bool title_shows_game(const std::vector<std::wstring> &titles) {
  for (const std::wstring &t : titles) {
    const std::wstring l = lower(t);
    if (l.rfind(L"mesen - ", 0) == 0 || l.rfind(L"mesence - ", 0) == 0)
      return true;
  }
  return false;
}

} // namespace mesen
