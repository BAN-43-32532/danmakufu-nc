module;
#include <cstdlib>  // GCC 16 GMF: keep libstdc++ outside SDK extern C before import std;
#include <windows.h>
module dnc.engine.core.vfs;
import std;
import dnc.vendor.deflate;
import dnc.engine.core.types;
import dnc.engine.assets.unicode;

namespace engine::vfs {
namespace {
using Bytes = std::span<std::byte const>;

struct Mapping {
  HANDLE      file{INVALID_HANDLE_VALUE}, mapping{};
  void const* data{};

  Mapping()                                  = default;
  Mapping(Mapping const&)                    = delete;
  Mapping(Mapping&&)                         = delete;
  auto operator=(Mapping const&) -> Mapping& = delete;
  auto operator=(Mapping&&) -> Mapping&      = delete;

  ~Mapping() {
    if (data) UnmapViewOfFile(data);
    if (mapping) CloseHandle(mapping);
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
  }

  auto view(std::wstring const& path) -> Bytes {
    file =
      CreateFileW(io::extended_path(path).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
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
    if (ok) std::ranges::copy(part, std::as_writable_bytes(std::span(&n, 1)).begin());
    return n;
  }

  auto string(unsigned page, bool strict) -> std::wstring {
    auto const unit = page ? 1uz : 2uz;
    auto       part = take(number() * unit);
    if (!ok || part.empty()) return {};
    if (page) {
      std::string input(part.size(), '\0');
      std::ranges::copy(part, std::as_writable_bytes(std::span(input)).begin());
      auto decoded = text::decode_ansi(input, page);
      if (!decoded || ((strict || page == 936) && text::to_codepage(*decoded, page) != input)) {
        ok = false;
        return {};
      }
      return *std::move(decoded);
    }
    static_assert(sizeof(wchar_t) == 2);
    std::wstring value(part.size() / sizeof(wchar_t), L'\0');
    std::ranges::copy(part, std::as_writable_bytes(std::span(value)).begin());
    return value;
  }
};

struct Decompressor {
  libdeflate_decompressor* handle{libdeflate_alloc_decompressor()};

  Decompressor()                                       = default;
  Decompressor(Decompressor const&)                    = delete;
  auto operator=(Decompressor const&) -> Decompressor& = delete;

  Decompressor(Decompressor&&)                    = delete;
  auto operator=(Decompressor&&) -> Decompressor& = delete;

  ~Decompressor() {
    if (handle) libdeflate_free_decompressor(handle);
  }
};

auto unpack(Bytes src, std::span<std::byte> out, std::size_t* written = nullptr, bool exact_input = false)
  -> libdeflate_result {
  thread_local Decompressor d;
  if (!d.handle) return LIBDEFLATE_BAD_DATA;
  if (!exact_input)
    return libdeflate_zlib_decompress(d.handle, src.data(), src.size(), out.data(), out.size(), written);
  std::size_t consumed{};
  auto const rc = libdeflate_zlib_decompress_ex(
    d.handle, src.data(), src.size(), out.data(), out.size(), &consumed, written
  );
  return rc == LIBDEFLATE_SUCCESS && consumed != src.size() ? LIBDEFLATE_BAD_DATA : rc;
}

constexpr auto invalid = std::unexpected(error::invalid_stream);

auto parse_archive(std::wstring const& path, bool& narrow, ArchiveIndex* index = nullptr) -> result<std::vector<Entry>> {
  Mapping                    mapping;
  auto const                 file      = mapping.view(path);
  constexpr std::string_view signature = "ArchiveFile";
  if (!std::ranges::starts_with(file, std::as_bytes(std::span(signature)))) return invalid;
  if (index && file.size() > 0x7fffffff) return invalid;
  Cursor                 table{file.subspan(signature.size())};
  auto const             count       = table.number();
  auto const             header_flag = table.take(1);
  auto const             compressed  = !header_flag.empty() && header_flag.front() != std::byte{};
  auto const             packed      = table.number();
  std::vector<std::byte> storage;
  if (index) {
    if (header_flag.empty() || header_flag.front() > std::byte{1} || packed > file.size() - 20) return invalid;
    index->compressed_table = compressed;
  }
  if (compressed) {
    auto const block = table.take(packed);
    if (!table.ok || !packed) return invalid;
    auto const limit = std::min<std::size_t>(packed * 1032uz, 256uz << 20u);
    for (auto n = std::min(limit, packed * 4uz);; n = std::min(n * 2, limit)) {
      storage.resize(n);
      std::size_t actual{};
      auto const  rc = unpack(block, storage, &actual, index != nullptr);
      if (rc == LIBDEFLATE_SUCCESS) {
        table.bytes = Bytes(storage).first(actual);
        break;
      }
      if (rc != LIBDEFLATE_INSUFFICIENT_SPACE || n == limit) return invalid;
    }
  }
  if (count > table.bytes.size() / 28) return invalid;
  if (!table.ok) return invalid;
  auto parse = [&](Cursor rows, unsigned page) -> result<std::vector<Entry>> {
    std::vector<Entry> entries;
    for (std::uint32_t i = 0; i < count; ++i) {
      Cursor     record{rows.take(rows.number())};
      Entry      entry{path, record.string(page, index != nullptr), record.string(page, index != nullptr)};
      auto const type   = record.number();
      entry.compressed  = type == 1;
      entry.size        = record.number();
      entry.packed      = record.number();
      entry.offset      = record.number();
      auto const length = entry.compressed ? entry.packed : entry.size;
      if (
        !rows.ok
        || !record.ok
        || !record.bytes.empty()
        || entry.name.empty()
        || type > 1
        || entry.offset > file.size()
        || length > file.size() - entry.offset
        || entry.size > static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())
        || entry.packed > static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())
        || entry.offset > static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())
        || length > static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())
        || (entry.compressed && entry.size > length * 1032)
      )
        return invalid;
      entries.push_back(std::move(entry));
    }
    if (compressed && !rows.bytes.empty()) return invalid;
    if (index) {
      auto const data_start = compressed ? 20uz + packed : file.size() - rows.bytes.size();
      for (auto const& entry: entries)
        if (entry.offset < data_start || (!entry.compressed && entry.packed && entry.packed != entry.size))
          return invalid;
      index->encoding = page == 932 ? IndexEncoding::cp932 : page == 936 ? IndexEncoding::cp936 : IndexEncoding::utf16;
    }
    return entries;
  };
  if (index) {
    switch (index->encoding) {
    case IndexEncoding::utf16: return parse(table, 0);
    case IndexEncoding::cp932: return parse(table, 932);
    case IndexEncoding::cp936: return parse(table, 936);
    case IndexEncoding::automatic: break;
    }
  }
  auto wide = parse(table, 0);
  if (wide) return wide;
  narrow                = true;
  // One code page for the complete index. Ambiguous legacy names retain CP932 priority.
  auto const preference = index ? text::CodepagePreference::automatic : text::script_codepage();
  if (preference != text::CodepagePreference::cp936) {
    auto japanese = parse(table, 932);
    if (japanese || preference == text::CodepagePreference::cp932) return japanese;
  }
  return parse(table, 936);
}
}  // namespace

auto index_archive(std::wstring const& path) -> result<std::vector<Entry>> {
  bool narrow{};
  return parse_archive(path, narrow);
}

auto inspect_index(std::wstring const& path, IndexEncoding encoding) -> result<ArchiveIndex> {
  ArchiveIndex index{encoding, false, {}};
  bool narrow{};
  auto entries = parse_archive(path, narrow, &index);
  if (!entries) return invalid;
  index.entries = std::move(*entries);
  return index;
}

auto Entry::read(std::span<std::byte> target) const -> status {
  if (target.size() != size) return std::unexpected(error::invalid_argument);
  auto source = io::File::reader(path);
  if (!source) return std::unexpected(error::read_failed);
  auto const end = source->size();
  if (!end || offset > *end || (compressed ? packed : size) > *end - offset) return std::unexpected(error::read_failed);
  if (!compressed) {
    if (!source->read_exact(offset, target)) return std::unexpected(error::read_failed);
    return {};
  }
  auto const storage = std::make_unique_for_overwrite<std::byte[]>(packed);
  auto const input   = std::span(storage.get(), packed);
  if (!source->read_exact(offset, input)) return invalid;
  if (packed && unpack(input, target) == LIBDEFLATE_SUCCESS) return {};
  // The public Woo FileArchiver labels verbatim copies CT_COMPRESS. Only
  // accept its equal lengths and plain table. Never mask a bad zlib checksum.
  if (packed != size) return invalid;
  std::byte table{};
  if (!source->read_exact(15, std::span(&table, 1)) || table != std::byte{}) return invalid;
  std::ranges::copy(input, target.begin());
  return {};
}

auto Entry::open() const -> result<ByteSource> {
  if (!compressed) {
    auto source = ByteSource::file(path.c_str(), {offset, size});
    if (!source.valid() || source.size() != size) return std::unexpected(error::read_failed);
    return source;
  }
  constexpr auto max_i32 = static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max());
  if (size > max_i32 || packed > max_i32 || size > packed * 1032) return invalid;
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
  if (!key.empty() && key.size() <= static_cast<std::size_t>(std::numeric_limits<int>::max())) {
    auto const src_len = static_cast<int>(key.size());
    auto const dst_len =
      LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, key.data(), src_len, nullptr, 0, nullptr, nullptr, 0);
    if (dst_len > 0) {
      std::wstring upper(static_cast<std::size_t>(dst_len), L'\0');
      if (
        LCMapStringEx(
          LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, key.data(), src_len, upper.data(), dst_len, nullptr, nullptr, 0
        )
        == dst_len
      )
        return upper;
    }
  }
  return key;
}
}  // namespace

auto FileSystem::is_mounted(std::wstring_view path) -> bool {
  std::scoped_lock const lock(mutex_);
  return mounted_paths_.contains(path);
}

auto FileSystem::mount(std::wstring const& path, std::wstring* conflict) -> result<bool> {
  if (is_mounted(path)) return false;
  auto const key      = mount_key(path);
  auto const remember = [&] {
    if (mounted_paths_.size() < 256) mounted_paths_.insert(path);
  };
  auto const already_mounted = [&] {
    if (!mounts_.contains(key)) return false;
    remember();
    return true;
  };
  {
    std::scoped_lock const lock(mutex_);
    if (already_mounted()) return false;
  }
  bool                   narrow{};
  auto                   entries = parse_archive(path, narrow);
  std::scoped_lock const lock(mutex_);
  if (already_mounted()) return false;
  if (!entries) return std::unexpected(entries.error());
  for (auto const& e: *entries)
    if (by_name_.contains(e.name)) {
      if (conflict) *conflict = e.name;
      return std::unexpected(error::invalid_argument);
    }
  auto& group_info  = mounts_[key];
  group_info.narrow = narrow;
  if (narrow) ++narrow_count_;
  auto& names = group_info.names;
  for (auto& e: *entries) {
    auto& group = by_name_[e.name];
    if (group.empty()) names.push_back(e.name);
    group.push_back(std::move(e));
  }
  remember();
  narrow_only_.store(narrow_count_ == mounts_.size());
  return true;
}

auto FileSystem::clear() -> bool {
  std::scoped_lock const lock(mutex_);
  if (mounts_.empty()) return false;
  by_name_.clear();
  mounts_.clear();
  narrow_count_ = 0;
  narrow_only_.store(false);
  mounted_paths_.clear();
  return true;
}

auto FileSystem::unmount(std::wstring const& path) -> bool {
  auto                   key = mount_key(path);
  std::scoped_lock const lock(mutex_);
  auto const             item = mounts_.find(key);
  if (item == mounts_.end()) return false;
  for (auto const& name: item->second.names) by_name_.erase(name);
  if (item->second.narrow) --narrow_count_;
  mounts_.erase(item);
  narrow_only_.store(narrow_count_ != 0 && narrow_count_ == mounts_.size());
  mounted_paths_.clear();
  return true;
}

auto FileSystem::resolve(std::wstring const& path, std::wstring_view module) -> result<Entry> {
  if (auto const size = io::file_size(path)) return Entry{path, {}, {}, 0, *size};
  // Woo gives loose files priority. Archive basenames are case-sensitive;
  // only a non-unique basename needs a directory match, in record order.
  std::scoped_lock const lock(mutex_);
  auto const             it = by_name_.find(std::wstring_view(path).substr(path.find_last_of(L"/\\") + 1));
  if (it == by_name_.end()) return std::unexpected(error::read_failed);
  if (it->second.size() == 1) return it->second.front();
  auto target = path;
  std::ranges::replace(target, L'\\', L'/');
  if (!module.empty()) {
    std::wstring prefix(module);
    std::ranges::replace(prefix, L'\\', L'/');
    auto const fold = [](std::wstring const& text) {
      if (!text.empty() && text.size() <= static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        auto const src_len = static_cast<int>(text.size());
        auto const dst_len =
          LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, text.data(), src_len, nullptr, 0, nullptr, nullptr, 0);
        if (dst_len > 0) {
          std::wstring upper(static_cast<std::size_t>(dst_len), L'\0');
          if (
            LCMapStringEx(
              LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, text.data(), src_len, upper.data(), dst_len, nullptr, nullptr, 0
            )
            == dst_len
          )
            return upper;
        }
      }
      return text;
    };
    auto const folded_target = fold(target);
    auto const folded_prefix = fold(prefix);
    if (folded_target.starts_with(folded_prefix) && target.size() >= prefix.size()) target.erase(0, prefix.size());
  }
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
  std::size_t off{};
  if (path.size() >= 2 && path[1] == L':') {
    off = 2;
  } else if (path.starts_with(L"\\\\") || path.starts_with(L"//")) {
    auto const server_end = path.find_first_of(L"/\\", 2);
    if (server_end == path.npos) off = path.size();
    else {
      auto const share_end = path.find_first_of(L"/\\", server_end + 1);
      off                  = share_end == path.npos ? path.size() : share_end;
    }
  }
  auto const drive = path.substr(0, off);
  auto const tail  = path.substr(off);
  auto const slash = tail.find_last_of(L"/\\");
  auto const start = slash == tail.npos ? 0 : slash + 1;
  auto const dir   = tail.substr(0, start);
  auto const file  = tail.substr(start);
  auto const dot   = file.rfind(L'.');
  auto const name  = dot == file.npos ? file : file.substr(0, dot);
  auto const ext   = dot == file.npos ? std::wstring_view{} : file.substr(dot);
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

auto canonicalize_path(std::wstring_view input) -> std::wstring {
  std::wstring normalized(input);
  std::ranges::replace(normalized, L'/', L'\\');
  std::wstring_view path = normalized;
  std::wstring      prefix;
  std::size_t       pos = 0;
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
  if (path.empty() || bytes.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) return false;
  return io::atomic_write(io::Path(path), bytes, durable).has_value();
}

auto read_file_bytes(std::wstring_view path, std::size_t min_size) -> result<std::vector<std::byte>> {
  if (path.empty()) return std::unexpected(error::invalid_argument);
  auto file = io::File::reader(io::Path(path));
  if (!file) return std::unexpected(error::read_failed);
  auto const size = file->size();
  if (!size || *size > std::numeric_limits<std::int32_t>::max() || *size < min_size)
    return std::unexpected(error::read_failed);
  auto out = std::vector<std::byte>(static_cast<std::size_t>(*size));
  if (!file->read_exact(0, out)) return std::unexpected(error::read_failed);
  return out;
}

auto inflate_zlib(std::span<std::byte const> src, std::optional<std::size_t> exact_output)
  -> result<std::vector<std::byte>> {
  if (src.empty()) return invalid;
  std::byte      dummy{};
  std::size_t    actual{};
  constexpr auto max_bytes = static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max());
  if (exact_output) {
    if (*exact_output > max_bytes) return std::unexpected(error::invalid_argument);
    std::vector<std::byte> out(*exact_output);
    auto const             target = *exact_output ? std::span(out) : std::span(&dummy, 0);
    if (unpack(src, target, &actual) != LIBDEFLATE_SUCCESS) return invalid;
    out.resize(actual);
    return out;
  }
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

auto create_directories(std::wstring_view path) -> bool { return io::directories(io::Path(path)); }
}  // namespace engine::vfs
