module;
#include <cstdint>
#include <cstdlib>
#include <libdeflate.h>
#include <windows.h>
module dnc.engine.vfs;
import std;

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

struct Decompressor {
  libdeflate_decompressor* handle{libdeflate_alloc_decompressor()};

  Decompressor()                                       = default;
  Decompressor(Decompressor const&)                    = delete;
  auto operator=(Decompressor const&) -> Decompressor& = delete;

  ~Decompressor() { libdeflate_free_decompressor(handle); }
};

auto unpack(Bytes src, std::span<std::byte> out, std::size_t* written = nullptr) -> libdeflate_result {
  thread_local Decompressor d;
  if (!d.handle) return LIBDEFLATE_BAD_DATA;
  return libdeflate_zlib_decompress(d.handle, src.data(), src.size(), out.data(), out.size(), written);
}

constexpr auto invalid = std::unexpected(error::invalid_stream);
}  // namespace

auto index_archive(std::wstring const& path) -> result<std::vector<Entry>> {
  Mapping    mapping;
  auto const file = mapping.view(path);
  if (file.empty() || std::memcmp(file.data(), "ArchiveFile", 11) != 0) return invalid;
  Cursor                 table{file.subspan(11)};
  auto const             count       = table.number();
  auto const             header_flag = table.take(1);
  auto const             compressed  = !header_flag.empty() && header_flag.front() != std::byte{};
  auto const             packed      = table.number();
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
      || !record.bytes.empty()
      || entry.name.empty()
      || type > 1
      || entry.offset > file.size()
      || length > file.size() - entry.offset
      || entry.size > INT32_MAX
      || entry.packed > INT32_MAX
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
  if (!source.valid()) return std::unexpected(error::read_failed);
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
  auto      flag = ByteSource::file(path.c_str(), {15, 1});
  std::byte table{};
  if (!flag.valid() || flag.read(std::span(&table, 1)) != 1 || table != std::byte{}) return invalid;
  std::ranges::copy(input, target.begin());
  return {};
}

auto Entry::open() const -> result<ByteSource> {
  if (!compressed) {
    auto source = ByteSource::file(path.c_str(), {offset, size});
    if (!source.valid() || source.size() != size) return std::unexpected(error::read_failed);
    return source;
  }
  if (size > INT32_MAX || packed > INT32_MAX || size > packed * 1032) return invalid;
  std::vector<std::byte> output(size);
  if (auto const s = read(output); !s) return std::unexpected(s.error());
  return ByteSource::owned(std::move(output));
}

namespace {
auto mount_key(std::wstring const& path) -> std::wstring {
  // Use the same absolute Win32 spelling as file opening, including . and ..
  auto         size = GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
  std::wstring key(size, L'\0');
  auto         used = size ? GetFullPathNameW(path.c_str(), size, key.data(), nullptr) : 0;
  if (used && used < size) key.resize(used);
  else key = path;
  std::ranges::replace(key, L'/', L'\\');
  if (!key.empty() && key.size() <= static_cast<std::size_t>(INT_MAX)) {
    auto const srcLen = static_cast<int>(key.size());
    auto const dstLen =
      LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, key.data(), srcLen, nullptr, 0, nullptr, nullptr, 0);
    if (dstLen > 0) {
      std::wstring upper(static_cast<std::size_t>(dstLen), L'\0');
      if (
        LCMapStringEx(
          LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, key.data(), srcLen, upper.data(), dstLen, nullptr, nullptr, 0
        )
        == dstLen
      )
        return upper;
    }
  }
  return key;
}
}  // namespace

auto FileSystem::is_mounted(std::wstring_view path) -> bool {
  std::lock_guard const lock(mutex_);
  return mounted_paths_.contains(path);
}

auto FileSystem::mount(std::wstring const& path, std::wstring* conflict) -> result<bool> {
  if (is_mounted(path)) return false;
  auto const key = mount_key(path);
  auto const remember = [&] {
    if (mounted_paths_.size() < 256) mounted_paths_.insert(path);
  };
  auto const already_mounted = [&] {
    if (!mounts_.contains(key)) return false;
    remember();
    return true;
  };
  {
    std::lock_guard const lock(mutex_);
    if (already_mounted()) return false;
  }
  auto                  entries = index_archive(path);
  std::lock_guard const lock(mutex_);
  if (already_mounted()) return false;
  if (!entries) return std::unexpected(entries.error());
  for (auto const& e: *entries)
    if (by_name_.contains(e.name)) {
      if (conflict) *conflict = e.name;
      return std::unexpected(error::invalid_argument);
    }
  auto& names = mounts_[key];
  for (auto& e: *entries) {
    auto& group = by_name_[e.name];
    if (group.empty()) names.push_back(e.name);
    group.push_back(std::move(e));
  }
  remember();
  return true;
}

auto FileSystem::clear() -> bool {
  std::lock_guard const lock(mutex_);
  if (mounts_.empty()) return false;
  by_name_.clear();
  mounts_.clear();
  mounted_paths_.clear();
  return true;
}

auto FileSystem::unmount(std::wstring const& path) -> bool {
  auto                  key = mount_key(path);
  std::lock_guard const lock(mutex_);
  auto const            item = mounts_.find(key);
  if (item == mounts_.end()) return false;
  for (auto const& name: item->second) by_name_.erase(name);
  mounts_.erase(item);
  mounted_paths_.clear();
  return true;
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

auto split_path(std::wstring_view path) noexcept -> PathParts {
  std::size_t const off   = (path.size() >= 2 && path[1] == L':') ? 2 : 0;
  auto const        drive = path.substr(0, off);
  auto const        tail  = path.substr(off);
  auto const        slash = tail.find_last_of(L"/\\");
  auto const        start = slash == tail.npos ? 0 : slash + 1;
  auto const        dir   = tail.substr(0, start);
  auto const        file  = tail.substr(start);
  auto const        dot   = file.rfind(L'.');
  auto const        name  = dot == file.npos ? file : file.substr(0, dot);
  auto const        ext   = dot == file.npos ? std::wstring_view{} : file.substr(dot);
  return {drive, dir, name, ext};
}

auto module_path() -> std::wstring {
  std::wstring path(MAX_PATH, L'\0');
  for (;;) {
    DWORD const n = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (n == 0) return {};
    if (n < path.size()) {
      path.resize(n);
      return path;
    }
    if (path.size() >= 32768) return {};
    path.resize(path.size() * 2);
  }
}

auto canonicalize_path(std::wstring_view path) -> std::wstring {
  std::wstring prefix;
  std::size_t  pos = 0;
  if (path.starts_with(L"\\\\")) {
    pos = 2;
    for (int n = 0; n < 2 && pos < path.size(); ++n) {
      auto const next = path.find(L'\\', pos);
      pos             = next == path.npos ? path.size() : next + 1;
    }
    prefix = path.substr(0, pos);
  } else if (path.size() >= 2 && path[1] == L':') {
    prefix = path.substr(0, path.size() > 2 && path[2] == L'\\' ? 3 : 2);
    pos    = prefix.size();
  } else if (!path.empty() && path[0] == L'\\') {
    prefix = L"\\";
    pos    = 1;
  }
  std::vector<std::wstring_view> parts;
  while (pos < path.size()) {
    auto const next = path.find(L'\\', pos);
    auto const end  = next == path.npos ? path.size() : next;
    auto const seg  = path.substr(pos, end - pos);
    if (seg == L"..") {
      if (!parts.empty()) parts.pop_back();
      else if (prefix.empty() || (prefix.size() == 2 && prefix[1] == L':')) prefix = L"\\";
    } else if (seg != L".") parts.push_back(seg);
    if (next == path.npos) break;
    pos = next + 1;
  }
  std::wstring res = prefix;
  for (std::size_t i = 0; i < parts.size(); ++i) {
    if (i > 0) res += L'\\';
    res += parts[i];
  }
  if (!path.empty() && path.back() == L'\\' && (res.empty() || res.back() != L'\\')) res += L'\\';
  return res.empty() ? std::wstring(L"\\") : res;
}

auto write_file_atomic(std::wstring_view path, std::span<std::byte const> bytes, bool durable) -> bool {
  if (path.empty() || bytes.size() > static_cast<std::size_t>(INT32_MAX)) return false;
  std::wstring const target(path);
  std::wstring       temp;
  HANDLE             hTemp = INVALID_HANDLE_VALUE;
  for (int attempt = 0; attempt < 4; ++attempt) {
    temp  = target
          + L"."
          + std::to_wstring(GetCurrentProcessId())
          + L"."
          + std::to_wstring(GetCurrentThreadId())
          + L"."
          + std::to_wstring(GetTickCount64())
          + L"."
          + std::to_wstring(attempt)
          + L".tmp";
    hTemp = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hTemp != INVALID_HANDLE_VALUE || GetLastError() != ERROR_FILE_EXISTS) break;
  }
  if (hTemp == INVALID_HANDLE_VALUE) return false;
  DWORD const total   = static_cast<DWORD>(bytes.size());
  DWORD       written = 0;
  bool        ok = (total == 0 || (WriteFile(hTemp, bytes.data(), total, &written, nullptr) != 0 && written == total))
                && (!durable || FlushFileBuffers(hTemp) != 0);
  if (CloseHandle(hTemp) == 0) ok = false;
  if (ok && MoveFileExW(temp.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | (durable ? MOVEFILE_WRITE_THROUGH : 0)) != 0)
    return true;
  DeleteFileW(temp.c_str());
  return false;
}

auto read_file_bytes(std::wstring_view path, std::size_t min_size) -> result<std::vector<std::byte>> {
  if (path.empty()) return std::unexpected(error::invalid_argument);
  std::wstring const target(path);
  HANDLE const       file =
    CreateFileW(target.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) return std::unexpected(error::read_failed);

  struct Guard {
    HANDLE h;

    ~Guard() { CloseHandle(h); }
  } close{file};

  LARGE_INTEGER size{};
  if (
    !GetFileSizeEx(file, &size)
    || size.QuadPart < 0
    || size.QuadPart > INT32_MAX
    || static_cast<std::size_t>(size.QuadPart) < min_size
  )
    return std::unexpected(error::read_failed);
  std::vector<std::byte> out(static_cast<std::size_t>(size.QuadPart));
  DWORD                  total = static_cast<DWORD>(out.size()), read = 0;
  if (total && (!ReadFile(file, out.data(), total, &read, nullptr) || read != total))
    return std::unexpected(error::read_failed);
  return out;
}

auto inflate_zlib(std::span<std::byte const> src, std::optional<std::size_t> exact_output)
  -> result<std::vector<std::byte>> {
  if (src.empty()) return invalid;
  std::byte   dummy{};
  std::size_t actual{};
  if (exact_output) {
    if (*exact_output > static_cast<std::size_t>(INT32_MAX)) return std::unexpected(error::invalid_argument);
    std::vector<std::byte> out(*exact_output);
    auto const             target = *exact_output ? std::span(out) : std::span(&dummy, 0);
    if (unpack(src, target, &actual) != LIBDEFLATE_SUCCESS) return invalid;
    out.resize(actual);
    return out;
  }
  constexpr auto         max_bytes = static_cast<std::size_t>(INT32_MAX);
  std::size_t            cap = src.size() > max_bytes / 4u ? max_bytes : std::max<std::size_t>(src.size() * 4u, 64u);
  std::vector<std::byte> out;
  for (;;) {
    out.resize(cap);
    auto const rc = unpack(src, out, &actual);
    if (rc == LIBDEFLATE_SUCCESS) {
      out.resize(actual);
      return out;
    }
    if (rc != LIBDEFLATE_INSUFFICIENT_SPACE || cap >= max_bytes) return invalid;
    cap = cap > max_bytes / 2u ? max_bytes : cap * 2u;
  }
}

auto create_directories(std::wstring_view path) -> bool {
  if (path.empty()) return false;
  std::wstring normalized(path);
  for (auto& ch: normalized)
    if (ch == L'/') ch = L'\\';

  auto directory_exists = [](std::wstring_view value) -> bool {
    std::wstring const name(value);
    DWORD const        attributes = GetFileAttributesW(name.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
  };

  std::size_t start{};
  if (normalized.starts_with(L"\\\\")) {
    auto const server_end = normalized.find(L'\\', 2);
    if (server_end == normalized.npos || server_end == 2) return false;
    auto const share_end = normalized.find(L'\\', server_end + 1);
    auto const root_end  = share_end == normalized.npos ? normalized.size() : share_end;
    if (root_end == server_end + 1 || !directory_exists(std::wstring_view(normalized).substr(0, root_end)))
      return false;
    start = share_end == normalized.npos ? normalized.size() : share_end + 1;
  } else if (normalized.size() >= 3 && normalized[1] == L':' && normalized[2] == L'\\') {
    if (!directory_exists(std::wstring_view(normalized).substr(0, 3))) return false;
    start = 3;
  } else if (normalized[0] == L'\\') {
    if (!directory_exists(std::wstring_view(normalized).substr(0, 1))) return false;
    start = 1;
  }

  std::size_t component_start = start;
  for (std::size_t end = start; end <= normalized.size(); ++end) {
    if (end != normalized.size() && normalized[end] != L'\\') continue;
    if (end > component_start) {
      std::wstring const prefix = normalized.substr(0, end);
      if (!CreateDirectoryW(prefix.c_str(), nullptr) && !directory_exists(prefix)) return false;
    }
    component_start = end + 1;
  }
  return true;
}
}  // namespace engine::vfs
