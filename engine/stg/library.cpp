module dnc.engine.stg.system;
import dnc.engine.platform.order;
import std;
import dnc.engine.core.directory;
import dnc.engine.core.utility;
import dnc.engine.session.vfs_host;

namespace engine::stg {
std::wstring Paths::get_system_resource_directory() { return get_module_directory() + L"resource/"; }

std::wstring Paths::get_system_image_directory() { return get_system_resource_directory() + L"img/"; }

std::wstring Paths::get_system_bgm_directory() { return get_system_resource_directory() + L"bgm/"; }

std::wstring Paths::get_system_se_directory() { return get_system_resource_directory() + L"se/"; }

std::wstring Paths::get_stg_script_root_directory() { return get_module_directory() + L"script/"; }

std::wstring Paths::get_stg_default_script_directory() { return get_stg_script_root_directory() + L"default_system/"; }

std::wstring Paths::get_player_script_root_directory() { return get_module_directory() + L"script/player/"; }

std::wstring Paths::get_replay_save_directory(std::wstring const& script_path) {
  std::wstring dir = PathProperty::get_file_directory(script_path) + L"replay/";
  return dir;
}

std::wstring Paths::get_common_data_path(std::wstring const& script_path, std::wstring_view area) {
  std::wstring dir_save  = PathProperty::get_file_directory(script_path) + L"data/";
  std::wstring name_main = PathProperty::get_file_name_without_extension(script_path);
  return dir_save + name_main + L"_common_" + std::wstring(area) + L".dat";
}

std::wstring Paths::extend_relative_to_full(std::wstring_view dir, std::wstring path) {
  std::ranges::replace(path, L'\\', L'/');
  if (path.starts_with(L"./")) path = std::wstring(dir) + path.substr(2);
  if (get_drive_name(path).empty()) path = get_module_directory() + path;
  return path;
}

auto ScriptInformation::create_script_information(
  runtime::ClientServices const& host,
  std::wstring const&            path,
  bool                           need,
  std::wstring*                  error
) -> Info {
  if (!host.files) return {};
  auto reader = host.files->resolve(path);
  if (!reader || !reader->open()) {
    if (host.warn) (*host.warn)(L"Cannot open file \"" + utility::PathProperty::reduce_module_directory(path) + L"\"");
    return {};
  }
  int const size = reader->size();
  if (size < 0) return {};
  std::string bytes(static_cast<std::size_t>(size), '\0');
  if (size && reader->read(std::as_writable_bytes(std::span(bytes))) != bytes.size()) return {};
  return create_script_information(path, L"", bytes, need, error);
}

auto ScriptInformation::create_script_information(
  std::wstring const& path,
  std::wstring_view   archive,
  std::string const&  bytes,
  bool                need,
  std::wstring*       error
) -> Info {
  auto data = parse_metadata({io::utf8_path(path), io::utf8_path(archive), std::as_bytes(std::span(bytes)), need});
  if (data) return std::make_unique<ScriptInformation>(std::move(*data));
  if (error && data.error().line && std::in_range<int>(data.error().line))
    *error = utility::parse_error(path, static_cast<int>(data.error().line), io::native_path(data.error().message));
  return {};
}

auto ScriptInformation::create_player_script_information_list(runtime::ClientServices const& host) const -> List {
  List result;
  for (auto const& path: player_paths({data_.path, io::utf8_path(utility::PathProperty::get_module_directory()), data_.players})) {
    auto info = create_script_information(host, io::native_path(path));
    if (info && info->type_code() == TYPE_PLAYER) result.emplace_back(std::move(info));
  }
  return result;
}

auto ScriptInformation::adapt(std::vector<ScriptMetadata> scripts) -> List {
  List result;
  result.reserve(scripts.size());
  for (auto& item: scripts) result.emplace_back(std::make_unique<ScriptInformation>(std::move(item)));
  return result;
}

auto ScriptInformation::create_script_information_list(std::wstring const& path, bool need) -> List {
  return adapt(scan_metadata(io::utf8_path(path), need));
}

auto ScriptInformation::find_player_script_information_list(std::wstring const& root) -> List {
  return adapt(find_players(io::utf8_path(root)));
}

void ScriptInformation::sort_player_list(List& list) {
  sort_players(list, std::identity{}, [](Info const& a, Info const& b) {
    if (!a || !b) return !a && b;
    return platform::path_before(a->get_script_path(), b->get_script_path());
  });
}

bool ScriptInformation::is_exclude_extension(std::wstring_view extension) { return excluded_extension(io::utf8_path(extension)); }
}  // namespace engine::stg
