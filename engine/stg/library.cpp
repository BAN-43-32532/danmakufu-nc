module;
#include <cstdint>
#include <cstdlib>
#include <windows.h>
module dnc.engine.stg.library;
import std;
import dnc.engine.core.utility;
import dnc.engine.runtime.vfs_host;

namespace engine::stg {
std::wstring Paths::GetSystemResourceDirectory() { return GetModuleDirectory() + L"resource/"; }

std::wstring Paths::GetSystemImageDirectory() { return GetSystemResourceDirectory() + L"img/"; }

std::wstring Paths::GetSystemBgmDirectory() { return GetSystemResourceDirectory() + L"bgm/"; }

std::wstring Paths::GetSystemSeDirectory() { return GetSystemResourceDirectory() + L"se/"; }

std::wstring Paths::GetStgScriptRootDirectory() { return GetModuleDirectory() + L"script/"; }

std::wstring Paths::GetStgDefaultScriptDirectory() { return GetStgScriptRootDirectory() + L"default_system/"; }

std::wstring Paths::GetPlayerScriptRootDirectory() { return GetModuleDirectory() + L"script/player/"; }

std::wstring Paths::GetReplaySaveDirectory(std::wstring const& scriptPath) {
  std::wstring dir = PathProperty::GetFileDirectory(scriptPath) + L"replay/";
  return dir;
}

std::wstring Paths::GetCommonDataPath(std::wstring const& scriptPath, std::wstring_view area) {
  std::wstring dirSave  = PathProperty::GetFileDirectory(scriptPath) + L"data/";
  std::wstring nameMain = PathProperty::GetFileNameWithoutExtension(scriptPath);
  return dirSave + nameMain + L"_common_" + std::wstring(area) + L".dat";
}

std::wstring Paths::ExtendRelativeToFull(std::wstring_view dir, std::wstring path) {
  std::ranges::replace(path, L'\\', L'/');
  if (path.starts_with(L"./")) path = std::wstring(dir) + path.substr(2);
  if (GetDriveName(path).empty()) path = GetModuleDirectory() + path;
  return path;
}

auto ScriptInformation::CreateScriptInformation(
  runtime::ClientServices const& host,
  std::wstring const&            path,
  bool                           need,
  std::wstring*                  error
) -> Info {
  if (!host.files) return {};
  auto reader = host.files->resolve(path);
  if (!reader || !reader->open()) {
    if (host.warn) host.warn(L"Cannot open file \"" + utility::PathProperty::ReduceModuleDirectory(path) + L"\"");
    return {};
  }
  int const size = reader->size();
  if (size < 0) return {};
  std::string bytes(static_cast<std::size_t>(size), '\0');
  if (size && reader->read(std::as_writable_bytes(std::span(bytes))) != bytes.size()) return {};
  return CreateScriptInformation(path, L"", bytes, need, error);
}

auto ScriptInformation::CreateScriptInformation(
  std::wstring const& path,
  std::wstring_view   archive,
  std::string const&  bytes,
  bool                need,
  std::wstring*       error
) -> Info {
  auto data = parse_metadata({path, archive, std::as_bytes(std::span(bytes)), need});
  if (data) return std::make_unique<ScriptInformation>(std::move(*data));
  if (error && data.error().line && std::in_range<int>(data.error().line))
    *error = utility::parse_error(path, static_cast<int>(data.error().line), data.error().message);
  return {};
}

auto ScriptInformation::CreatePlayerScriptInformationList(runtime::ClientServices const& host) const -> List {
  List result;
  for (auto const& path: player_paths({data_.path, utility::PathProperty::GetModuleDirectory(), data_.players})) {
    auto info = CreateScriptInformation(host, path);
    if (info && info->GetType() == TYPE_PLAYER) result.emplace_back(std::move(info));
  }
  return result;
}

auto ScriptInformation::adapt(std::vector<ScriptMetadata> scripts) -> List {
  List result;
  result.reserve(scripts.size());
  for (auto& item: scripts) result.emplace_back(std::make_unique<ScriptInformation>(std::move(item)));
  return result;
}

auto ScriptInformation::CreateScriptInformationList(std::wstring const& path, bool need) -> List {
  return adapt(scan_metadata(path, need));
}

auto ScriptInformation::FindPlayerScriptInformationList(std::wstring const& root) -> List {
  return adapt(find_players(root));
}

void ScriptInformation::SortPlayerList(List& list) {
  sort_players(list, std::identity{}, [](Info const& a, Info const& b) {
    if (!a || !b) return !a && b;
    auto order =
      CompareStringW(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, a->data_.path.c_str(), -1, b->data_.path.c_str(), -1);
    return order ? order == CSTR_LESS_THAN : a->data_.path < b->data_.path;
  });
}

bool ScriptInformation::IsExcludeExtention(std::wstring_view extension) { return excluded_extension(extension); }
}  // namespace engine::stg
