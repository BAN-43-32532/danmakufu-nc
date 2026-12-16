module;
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <libdeflate.h>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <windows.h>
module dnh.engine.vfs;

namespace engine::vfs {
namespace {
using Bytes = std::span<std::byte const>;

struct Mapping {
  HANDLE      file{INVALID_HANDLE_VALUE}, mapping{};
  void const* data{};

  ~Mapping() {
    if (data) UnmapViewOfFile(data);
    if (mapping) CloseHandle(mapping);
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
  }

  auto view(std::wstring const& path) -> Bytes {
    file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    LARGE_INTEGER size{};
    if (file == INVALID_HANDLE_VALUE || !GetFileSizeEx(file, &size) || size.QuadPart < 20) return {};
    mapping = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
    if (!mapping) return {};
    data = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
    if (!data) return {};
    return {static_cast<std::byte const*>(data), static_cast<std::size_t>(size.QuadPart)};
  }
};

struct Cursor {
  Bytes bytes;
  bool  ok{true};

  auto take(std::size_t n) -> Bytes {
    if (n > bytes.size()) {
      ok = false;
      return {};
    }
    auto const part = bytes.first(n);
    bytes           = bytes.subspan(n);
    return part;
  }

  auto number() -> std::uint32_t {
    auto const    part = take(4);
    std::uint32_t n{};
    if (ok) std::memcpy(&n, part.data(), 4);
    return n;
  }

  auto string() -> std::wstring {
    auto const   part = take(number() * sizeof(wchar_t));
    std::wstring value(part.size() / sizeof(wchar_t), L'\0');
    if (!part.empty()) std::memcpy(value.data(), part.data(), part.size());
    return value;
  }
};

auto unpack(Bytes src, std::span<std::byte> out, std::size_t* written = nullptr) -> libdeflate_result {
  auto* d = libdeflate_alloc_decompressor();
  if (!d) return LIBDEFLATE_BAD_DATA;
  auto const rc = libdeflate_zlib_decompress(d, src.data(), src.size(), out.data(), out.size(), written);
  libdeflate_free_decompressor(d);
  return rc;
}

constexpr auto invalid = std::unexpected(error::invalid_stream);
}  // namespace

auto index_archive(std::wstring const& path) -> result<std::vector<Entry>> {
  Mapping    mapping;
  auto const file = mapping.view(path);
  if (file.empty() || std::memcmp(file.data(), "ArchiveFile", 11) != 0) return invalid;
  Cursor                 table{file.subspan(11)};
  auto const             count      = table.number();
  auto const             compressed = table.take(1).front() != std::byte{};
  auto const             packed     = table.number();
  std::vector<std::byte> storage;
  if (compressed) {
    auto const block = table.take(packed);
    if (!table.ok || !packed) return invalid;
    auto const limit = std::min<std::size_t>(packed * 1032uz, 256uz << 20u);
    for (auto n = std::min(limit, packed * 4uz);; n = std::min(n * 2, limit)) {
      storage.resize(n);
      std::size_t actual{};
      auto const  rc = unpack(block, storage, &actual);
      if (rc == LIBDEFLATE_SUCCESS) {
        table.bytes = Bytes(storage).first(actual);
        break;
      }
      if (rc != LIBDEFLATE_INSUFFICIENT_SPACE || n == limit) return invalid;
    }
  }
  if (count > table.bytes.size() / 28) return invalid;
  std::vector<Entry> entries;
  for (std::uint32_t i = 0; i < count; ++i) {
    Cursor     record{table.take(table.number())};
    Entry      entry{path, record.string(), record.string()};
    auto const type   = record.number();
    entry.compressed  = type == 1;
    entry.size        = record.number();
    entry.packed      = record.number();
    entry.offset      = record.number();
    auto const length = entry.compressed ? entry.packed : entry.size;
    if (
      !table.ok
      || !record.ok
      || type > 1
      || entry.offset > file.size()
      || length > file.size() - entry.offset
      || entry.size > INT32_MAX
      || entry.offset > INT32_MAX
      || length > INT32_MAX
      || (entry.compressed && entry.size > length * 1032)
    )
      return invalid;
    entries.push_back(std::move(entry));
  }
  return entries;
}

auto Entry::read(std::span<std::byte> target) const -> status {
  if (target.size() != size) return std::unexpected(error::invalid_argument);
  auto source = ByteSource::file(path.c_str(), {offset, compressed ? packed : size});
  if (!compressed) {
    if (source.read(target) != size) return std::unexpected(error::read_failed);
    return {};
  }
  if (source.size() != packed) return invalid;
  std::vector<std::byte> input(packed);
  if (source.read(input) != packed) return invalid;
  if (packed && unpack(input, target) == LIBDEFLATE_SUCCESS) return {};
  // The public Woo FileArchiver labels verbatim copies CT_COMPRESS. Only
  // accept its equal lengths and plain table. Never mask a bad zlib checksum.
  if (packed != size) return invalid;
  if (packed >= 2) {
    auto const cmf = std::to_integer<unsigned>(input[0]);
    auto const flg = std::to_integer<unsigned>(input[1]);
    if ((cmf & 15u) == 8u && cmf <= 120u && (cmf * 256u + flg) % 31u == 0u) return invalid;
  }
  auto      flag = ByteSource::file(path.c_str(), {15, 1});
  std::byte table{};
  if (flag.read(std::span(&table, 1)) != 1 || table != std::byte{}) return invalid;
  std::ranges::copy(input, target.begin());
  return {};
}

auto Entry::open() const -> result<ByteSource> {
  if (!compressed) {
    auto source = ByteSource::file(path.c_str(), {offset, size});
    if (source.size() != size) return std::unexpected(error::read_failed);
    return source;
  }
  if (size > INT32_MAX || packed > INT32_MAX || size > packed * 1032) return invalid;
  std::vector<std::byte> output(size);
  if (auto const s = read(output); !s) return std::unexpected(s.error());
  return ByteSource::owned(std::move(output));
}

auto FileSystem::mount(std::wstring const& path, std::wstring* conflict) -> status {
  std::lock_guard const lock(mutex_);
  if (mounts_.contains(path)) return {};
  auto entries = index_archive(path);
  if (!entries) return std::unexpected(entries.error());
  for (auto const& e: *entries)
    if (by_name_.contains(e.name)) {
      if (conflict) *conflict = e.name;
      return std::unexpected(error::invalid_argument);
    }
  auto& names = mounts_[path];
  for (auto& e: *entries) {
    auto& group = by_name_[e.name];
    if (group.empty()) names.push_back(e.name);
    group.push_back(std::move(e));
  }
  return {};
}

auto FileSystem::clear() -> void {
  std::lock_guard const lock(mutex_);
  by_name_.clear();
  mounts_.clear();
}

auto FileSystem::unmount(std::wstring const& path) -> void {
  std::lock_guard const lock(mutex_);
  auto const            item = mounts_.find(path);
  if (item == mounts_.end()) return;
  for (auto const& name: item->second) by_name_.erase(name);
  mounts_.erase(item);
}

auto FileSystem::resolve(std::wstring const& path, std::wstring_view module) -> result<Entry> {
  WIN32_FILE_ATTRIBUTE_DATA info{};
  if (
    GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info)
    && !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
  )
    return Entry{path, {}, {}, 0, (std::uint64_t{info.nFileSizeHigh} << 32u) | info.nFileSizeLow};
  // Woo gives loose files priority. Archive basenames are case-sensitive;
  // only a non-unique basename needs a directory match, in record order.
  std::lock_guard const lock(mutex_);
  auto const            it = by_name_.find(std::wstring_view(path).substr(path.find_last_of(L"/\\") + 1));
  if (it == by_name_.end()) return std::unexpected(error::read_failed);
  if (it->second.size() == 1) return it->second.front();
  auto target = path;
  if (!module.empty())
    for (auto pos = target.find(module); pos != target.npos; pos = target.find(module, pos))
      target.erase(pos, module.size());
  std::ranges::replace(target, L'\\', L'/');
  for (auto const& e: it->second) {
    auto dir = e.directory;
    std::ranges::replace(dir, L'\\', L'/');
    if (target.contains(dir)) return e;
  }
  return std::unexpected(error::read_failed);
}

auto FileSystem::open(std::wstring const& path, std::wstring_view module) -> result<ByteSource> {
  auto const entry = resolve(path, module);
  if (!entry) return std::unexpected(entry.error());
  return entry->open();
}
}  // namespace engine::vfs
