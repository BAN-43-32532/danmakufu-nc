export module dnc.engine.core.directory;
import std;
export import dnc.engine.core.type;

export namespace engine::io {
[[nodiscard]] auto utf8_path(std::wstring_view path) -> std::string;

[[nodiscard]] inline auto utf8_path(std::string_view path) -> std::string {
  return path.contains('\0') ? std::string{} : std::string{path};
}

[[nodiscard]] auto native_path(std::string_view path) -> Path;

[[nodiscard]] auto native_path(std::wstring_view path) -> Path;
[[nodiscard]] auto wide_path(std::string_view path) -> std::wstring;

[[nodiscard]] inline auto wide_path(std::wstring_view path) -> std::wstring { return std::wstring{path}; }

struct DirEntry {
  std::string name;
  bool        is_directory{}, is_regular_file{}, is_reparse_point{};
};

[[nodiscard]] auto list_directory(std::string_view path) -> result<std::vector<DirEntry>>;
}  // namespace engine::io
