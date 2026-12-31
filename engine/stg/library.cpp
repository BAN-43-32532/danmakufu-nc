module dnc.engine.stg.system;
import dnc.engine.platform.order;
import std;
import dnc.engine.core.utility;
import dnc.engine.session.vfs_host;

namespace ranges = std::ranges;

namespace engine::stg {
auto Paths::get_system_resource_directory() -> std::string { return module_directory() + "resource/"; }

auto Paths::get_system_image_directory() -> std::string { return get_system_resource_directory() + "img/"; }

auto Paths::get_system_bgm_directory() -> std::string { return get_system_resource_directory() + "bgm/"; }

auto Paths::get_system_se_directory() -> std::string { return get_system_resource_directory() + "se/"; }

auto Paths::get_stg_script_root_directory() -> std::string { return module_directory() + "script/"; }

auto Paths::get_stg_default_script_directory() -> std::string {
  return get_stg_script_root_directory() + "default_system/";
}

auto Paths::get_player_script_root_directory() -> std::string { return module_directory() + "script/player/"; }

auto Paths::get_replay_save_directory(std::string const& script_path) -> std::string {
  std::string dir = PathProperty::get_file_directory(script_path) + "replay/";
  return dir;
}

auto Paths::get_common_data_path(std::string const& script_path, std::string_view area) -> std::string {
  std::string dir_save  = PathProperty::get_file_directory(script_path) + "data/";
  std::string name_main = PathProperty::get_file_name_without_extension(script_path);
  return dir_save + name_main + "_common_" + std::string(area) + ".dat";
}

auto Paths::extend_relative_to_full(std::string_view dir, std::string path) -> std::string {
  ranges::replace(path, '\\', '/');
  if (path.starts_with("./")) path = std::string(dir) + path.substr(2);
  // Legacy directives use a leading slash for game-relative paths. Preserve
  // drive and UNC paths, and paths already expanded against the POSIX game root.
  if (!get_drive_name(path).empty()) return path;
  auto const root = module_directory();
  if (path.starts_with(root)) return path;
  if (path.starts_with('/')) path.erase(0, 1);
  return root + path;
}

auto ScriptInformation::create_script_information(
  runtime::ClientServices const& host,
  std::string const&             path,
  bool                           need,
  std::string*                   error
) -> Info {
  if (!host.files) return {};
  auto reader = host.files->resolve(path);
  if (!reader || !reader->open()) {
    if (host.warn)
      host.warn(
        script::to_script_text("Cannot open file \"" + utility::PathProperty::reduce_module_directory(path) + "\"")
      );
    return {};
  }
  int const size = reader->size();
  if (size < 0) return {};
  std::string bytes(static_cast<std::size_t>(size), '\0');
  if (size && reader->read(std::as_writable_bytes(std::span(bytes))) != bytes.size()) return {};
  return create_script_information(path, "", bytes, need, error, host.dialect && host.dialect->semantics.typed_int64);
}

auto ScriptInformation::create_script_information(
  std::string const& path,
  std::string_view   archive,
  std::string const& bytes,
  bool               need,
  std::string*       error,
  bool               extended
) -> Info {
  auto data = parse_metadata({path, archive, std::as_bytes(std::span(bytes)), need, extended});
  if (data) return std::make_unique<ScriptInformation>(std::move(*data));
  if (error && data.error().line && std::in_range<int>(data.error().line))
    *error = utility::parse_error(path, static_cast<int>(data.error().line), data.error().message);
  return {};
}

auto ScriptInformation::create_player_script_information_list(runtime::ClientServices const& host) const -> List {
  List result;
  for (auto const& path: player_paths({data_.path, utility::PathProperty::module_directory(), data_.players})) {
    auto info = create_script_information(host, path);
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

auto ScriptInformation::create_script_information_list(std::string const& path, bool need, bool extended) -> List {
  return adapt(scan_metadata(path, need, extended));
}

auto ScriptInformation::find_player_script_information_list(std::string const& root, bool extended) -> List {
  return adapt(find_players(root, extended));
}

auto ScriptInformation::sort_player_list(List& list) -> void {
  sort_players(list, std::identity{}, [](Info const& a, Info const& b) {
    if (!a || !b) return !a && b;
    return platform::path_before(a->get_script_path(), b->get_script_path());
  });
}

auto ScriptInformation::is_exclude_extension(std::string_view extension, bool extended) -> bool {
  return excluded_extension(extension, extended);
}
}  // namespace engine::stg
