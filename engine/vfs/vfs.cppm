module;
#include <cstddef>
#include <cstdint>
#include <expected>
#include <map>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <vector>
export module dnh.engine.vfs;
export import dnh.engine.core.types;

export namespace engine::vfs {
struct Entry {
  std::wstring       path, directory, name;
  std::uint64_t      offset{}, size{}, packed{};
  bool               compressed{};
  [[nodiscard]] auto read(std::span<std::byte> target) const -> status;
  [[nodiscard]] auto open() const -> result<ByteSource>;
};

[[nodiscard]] auto index_archive(std::wstring const& path) -> result<std::vector<Entry>>;

class FileSystem {
  std::mutex                                              mutex_;
  std::map<std::wstring, std::vector<Entry>, std::less<>> by_name_;
  std::map<std::wstring, std::vector<std::wstring>>       mounts_;

 public:
  [[nodiscard]] auto mount(std::wstring const& path, std::wstring* conflict = nullptr) -> status;
  auto               clear() -> void;
  auto               unmount(std::wstring const& path) -> void;
  [[nodiscard]] auto resolve(std::wstring const& path, std::wstring_view module = {}) -> result<Entry>;
  [[nodiscard]] auto open(std::wstring const& path, std::wstring_view module = {}) -> result<ByteSource>;
};
}  // namespace engine::vfs
