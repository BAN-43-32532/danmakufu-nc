module;
#include <version>
#include <windows.h>
module dnc.engine.core.vfs;
import std;
import dnc.vendor.deflate;
import dnc.engine.core.type;
import dnc.engine.asset.unicode;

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

  auto view(std::string const& path) -> Bytes {
    file = CreateFileW(
      io::extended_path(io::native_path(path)).c_str(),
      GENERIC_READ,
      FILE_SHARE_READ,
      nullptr,
      OPEN_EXISTING,
      0,
      nullptr
    );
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

  auto string(unsigned page, bool strict) -> std::string {
    auto const unit = page ? 1uz : 2uz;
    auto       part = take(number() * unit);
    if (!ok || part.empty()) return {};
    if (page) {
      std::string input(part.size(), '\0');
      std::ranges::copy(part, std::as_writable_bytes(std::span(input)).begin());
      auto decoded = text::decode_ansi(input, page);
      if (input.contains('\0') || !decoded || ((strict || page == 936) && text::to_codepage(*decoded, page) != input)) {
        ok = false;
        return {};
      }
      return page == 65001 ? std::move(input) : io::utf8_path(*decoded);
    }
    static_assert(sizeof(wchar_t) == 2);
    std::wstring value(part.size() / sizeof(wchar_t), L'\0');
    std::ranges::copy(part, std::as_writable_bytes(std::span(value)).begin());
    auto encoded = text::to_utf8(value);
    if (!encoded || encoded->contains('\0')) ok = false;
    return encoded.value_or("");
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
  auto const  rc =
    libdeflate_zlib_decompress_ex(d.handle, src.data(), src.size(), out.data(), out.size(), &consumed, written);
  return rc == LIBDEFLATE_SUCCESS && consumed != src.size() ? LIBDEFLATE_BAD_DATA : rc;
}

constexpr auto invalid = std::unexpected(error::invalid_stream);

auto decode_table(Bytes block, bool strict) -> result<std::vector<std::byte>> {
  if (block.empty() || block.size() > (256uz << 20u)) return invalid;
  auto const             limit = std::ranges::min(block.size() * 1032uz, 256uz << 20u);
  std::vector<std::byte> storage;
  for (auto n = std::ranges::min(limit, block.size() * 4);; n = std::ranges::min(n * 2, limit)) {
    storage.resize(n);
    std::size_t actual{};
    auto const  rc = unpack(block, storage, &actual, strict);
    if (rc == LIBDEFLATE_SUCCESS) {
      storage.resize(actual);
      return storage;
    }
    if (rc != LIBDEFLATE_INSUFFICIENT_SPACE || n == limit) return invalid;
  }
}

auto parse_ph3sx(std::string const& path, Bytes file, ArchiveIndex* index, std::string_view requested_key)
  -> result<std::vector<Entry>> {
  if (file.size() < 28) return invalid;
  auto [base, step] = ph3sx_keys(requested_key);
  std::array<std::byte, 28> header{};
  std::ranges::copy(file.first(header.size()), header.begin());
  shift_block(header, base, step);
  constexpr std::string_view magic{"DNHARC\0\0", 8};
  if (!std::ranges::equal(std::span(header).first(8), std::as_bytes(std::span(magic)))) {
    if (!requested_key.empty()) return invalid;
    base = std::to_integer<std::uint8_t>(file[0] ^ std::byte{'D'});
    step = static_cast<std::uint8_t>(std::to_integer<unsigned>(file[1] ^ std::byte{'N'}) - base);
    std::ranges::copy(file.first(header.size()), header.begin());
    shift_block(header, base, step);
    if (!std::ranges::equal(std::span(header).first(8), std::as_bytes(std::span(magic)))) return invalid;
  }
  Cursor     fields{Bytes(header).subspan(16)};
  auto const count        = fields.number();
  auto const table_offset = fields.number();
  auto const table_size   = fields.number();
  if (table_offset < 28 || table_offset > file.size() || table_size != file.size() - table_offset) return invalid;
  if (table_size > (256uz << 20u)) return invalid;
  std::vector<std::byte> table(file.begin() + table_offset, file.end());
  shift_block(table, base, step);
  auto decoded = decode_table(table, true);
  if (!decoded) return invalid;
  if (count > decoded->size() / 25) return invalid;
  Cursor             rows{Bytes(*decoded)};
  std::vector<Entry> entries;
  entries.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    auto record_size  = rows.number();
    auto record_bytes = rows.take(record_size);
    if (!rows.ok || record_bytes.empty()) return invalid;
    Cursor record{record_bytes};
    auto   normalized = record.string(0, true);
    if (!record.ok || normalized.empty()) return invalid;
    auto type = record.take(1);
    if (!record.ok || type.empty()) return invalid;
    auto full       = record.number();
    auto packed     = record.number();
    auto offset     = record.number();
    auto local_base = record.take(1);
    auto local_step = record.take(1);
    if (!record.ok || !record.bytes.empty() || type.front() > std::byte{1}) return invalid;
    std::ranges::replace(normalized, '\\', '/');
    if (normalized.contains(':') || normalized.find_first_of("<>\"|?*") != normalized.npos) return invalid;
    for (auto component: std::views::split(normalized, '/')) {
      auto part = std::string_view(component);
      if (part.empty() || part == "." || part == ".." || part.back() == '.' || part.back() == ' ') return invalid;
      if (std::ranges::any_of(part, [](unsigned char c) { return c < 0x20; })) return invalid;
    }
    auto       slash      = normalized.find_last_of('/');
    // The upstream writer can leave CT_ZLIB on an empty file with no stream.
    bool const compressed = type.front() == std::byte{1} && (full || packed);
    Entry      entry{
      path,
      slash == normalized.npos ? std::string{} : normalized.substr(0, slash + 1),
      slash == normalized.npos ? normalized : normalized.substr(slash + 1),
      offset,
      full,
      packed,
      compressed,
      Cipher::linear,
      static_cast<std::uint8_t>(local_base.front()),
      static_cast<std::uint8_t>(local_step.front())
    };
    auto length = entry.compressed ? packed : full;
    if (
      full > 0x7fffffffu
      || offset < 28
      || offset > table_offset
      || length > table_offset - offset
      || (entry.compressed ? !packed || full > packed * 1032ull : packed && packed != full)
    )
      return invalid;
    entries.push_back(std::move(entry));
  }
  if (!rows.bytes.empty()) return invalid;
  if (index) {
    index->encoding         = IndexEncoding::ph3sx;
    index->compressed_table = true;
  }
  return entries;
}

// Standard ph3sx has a 32-bit version. Its writer can leave headerSize
// at the uncompressed length. Bound allocation by the actual encrypted tail.
auto parse_ph3sx_standard(std::string const& path, Bytes file, ArchiveIndex* index, std::string_view requested_key)
  -> result<std::vector<Entry>> {
  if (file.size() < 24) return invalid;
  auto [base, step] = ph3sx_keys(requested_key);
  std::array<std::byte, 24> header{};
  std::ranges::copy(file.first(header.size()), header.begin());
  shift_block(header, base, step);
  constexpr std::string_view magic{"DNHARC\0\0", 8};
  if (!std::ranges::equal(std::span(header).first(8), std::as_bytes(std::span(magic)))) {
    if (!requested_key.empty()) return invalid;
    base = std::to_integer<std::uint8_t>(file[0] ^ std::byte{'D'});
    step = static_cast<std::uint8_t>(std::to_integer<unsigned>(file[1] ^ std::byte{'N'}) - base);
    std::ranges::copy(file.first(header.size()), header.begin());
    shift_block(header, base, step);
    if (!std::ranges::equal(std::span(header).first(8), std::as_bytes(std::span(magic)))) return invalid;
  }
  Cursor     fields{Bytes(header).subspan(12)};
  auto const count        = fields.number();
  auto const table_offset = fields.number();
  auto const table_size   = fields.number();
  if (table_offset < 24 || table_offset > file.size() || table_size < file.size() - table_offset) return invalid;
  if (file.size() - table_offset > (256uz << 20u)) return invalid;
  std::vector<std::byte> table(file.begin() + table_offset, file.end());
  shift_block(table, base, step);
  auto decoded = decode_table(table, false);
  if (!decoded) return invalid;
  if (count > decoded->size() / 25) return invalid;
  Cursor             rows{Bytes(*decoded)};
  std::vector<Entry> entries;
  entries.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    auto record_size  = rows.number();
    auto record_bytes = rows.take(record_size);
    if (!rows.ok || record_bytes.empty()) return invalid;
    Cursor record{record_bytes};
    auto   normalized = record.string(0, true);
    if (!record.ok || normalized.empty()) return invalid;
    auto type = record.take(1);
    if (!record.ok || type.empty()) return invalid;
    auto full       = record.number();
    auto packed     = record.number();
    auto offset     = record.number();
    auto local_base = record.take(1);
    auto local_step = record.take(1);
    if (!record.ok || !record.bytes.empty() || type.front() > std::byte{1}) return invalid;
    std::ranges::replace(normalized, '\\', '/');
    if (normalized.contains(':') || normalized.find_first_of("<>\"|?*") != normalized.npos) return invalid;
    for (auto component: std::views::split(normalized, '/')) {
      auto part = std::string_view(component);
      if (part.empty() || part == "." || part == ".." || part.back() == '.' || part.back() == ' ') return invalid;
      if (std::ranges::any_of(part, [](unsigned char c) { return c < 0x20; })) return invalid;
    }
    auto       slash      = normalized.find_last_of('/');
    // The upstream writer can leave CT_ZLIB on an empty file with no stream.
    bool const compressed = type.front() == std::byte{1} && (full || packed);
    Entry      entry{
      path,
      slash == normalized.npos ? std::string{} : normalized.substr(0, slash + 1),
      slash == normalized.npos ? normalized : normalized.substr(slash + 1),
      offset,
      full,
      packed,
      compressed,
      Cipher::linear,
      static_cast<std::uint8_t>(local_base.front()),
      static_cast<std::uint8_t>(local_step.front())
    };
    auto length = entry.compressed ? packed : full;
    if (
      full > 0x7fffffffu
      || offset < 24
      || offset > table_offset
      || length > table_offset - offset
      || (entry.compressed ? !packed || full > packed * 1032ull : packed && packed != full)
    )
      return invalid;
    entries.push_back(std::move(entry));
  }
  if (!rows.bytes.empty()) return invalid;
  if (index) {
    index->encoding         = IndexEncoding::ph3sx;
    index->compressed_table = true;
  }
  return entries;
}

auto parse_ph3sx_v130(std::string const& path, Bytes file, ArchiveIndex* index, std::string_view key)
  -> result<std::vector<Entry>> {
  std::array<std::byte, 20> header{};
  if (file.size() < header.size()) return invalid;
  auto [base, step] = v130_keys(key);
  std::ranges::copy(file.first(header.size()), header.begin());
  shift_block_sp(header, base, step);
  constexpr std::string_view magic{"DNHARC\0\0", 8};
  if (!std::ranges::equal(Bytes(header).first(8), std::as_bytes(std::span(magic)))) return invalid;
  Cursor     fields{Bytes(header).subspan(8)};
  auto const count = fields.number(), table_offset = fields.number(), table_size = fields.number();
  if (
    table_offset < header.size()
    || table_offset > file.size()
    || table_size != file.size() - table_offset
    || table_size > (256uz << 20u)
  )
    return invalid;
  std::vector<std::byte> table(file.begin() + table_offset, file.end());
  shift_block_sp(table, base, step);
  auto decoded = decode_table(table, true);
  if (!decoded) return invalid;
  if (count > decoded->size() / 25) return invalid;
  Cursor             rows{Bytes(*decoded)};
  std::vector<Entry> entries;
  entries.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    auto record_size  = rows.number();
    auto record_bytes = rows.take(record_size);
    if (!rows.ok || record_bytes.empty()) return invalid;
    Cursor     record{record_bytes};
    auto       directory = record.string(0, true);
    auto const name      = record.string(0, true);
    if (!record.ok || name.empty()) return invalid;
    if (!directory.empty() && !directory.ends_with('/') && !directory.ends_with('\\')) directory += '/';
    auto normalized = directory + name;
    if (!record.ok || normalized.empty()) return invalid;
    auto type = record.take(1);
    if (!record.ok || type.empty()) return invalid;
    auto full       = record.number();
    auto packed     = record.number();
    auto offset     = record.number();
    auto local_base = record.take(1);
    auto local_step = record.take(1);
    if (!record.ok || !record.bytes.empty() || type.front() > std::byte{1}) return invalid;
    std::ranges::replace(normalized, '\\', '/');
    if (normalized.contains(':') || normalized.find_first_of("<>\"|?*") != normalized.npos) return invalid;
    for (auto component: std::views::split(normalized, '/')) {
      auto part = std::string_view(component);
      if (part.empty() || part == "." || part == ".." || part.back() == '.' || part.back() == ' ') return invalid;
      if (std::ranges::any_of(part, [](unsigned char c) { return c < 0x20; })) return invalid;
    }
    auto       slash      = normalized.find_last_of('/');
    // The upstream writer can leave CT_ZLIB on an empty file with no stream.
    bool const compressed = type.front() == std::byte{1} && (full || packed);
    Entry      entry{
      path,
      slash == normalized.npos ? std::string{} : normalized.substr(0, slash + 1),
      slash == normalized.npos ? normalized : normalized.substr(slash + 1),
      offset,
      full,
      packed,
      compressed,
      Cipher::nonlinear_sp,
      static_cast<std::uint8_t>(local_base.front()),
      static_cast<std::uint8_t>(local_step.front())
    };
    auto length = entry.compressed ? packed : full;
    if (
      full > 0x7fffffffu
      || offset < 20
      || offset > table_offset
      || length > table_offset - offset
      || (entry.compressed ? !packed || full > packed * 1032ull : packed && packed != full)
    )
      return invalid;
    entries.push_back(std::move(entry));
  }
  if (!rows.bytes.empty()) return invalid;
  if (index) {
    index->encoding         = IndexEncoding::ph3sx_sp;
    index->compressed_table = true;
  }
  return entries;
}

auto parse_archive(
  std::string const& path,
  bool&              narrow,
  ArchiveIndex*      index       = nullptr,
  std::string_view   key         = {},
  std::uint64_t      read_offset = 0
) -> result<std::vector<Entry>> {
  Mapping    mapping;
  auto const raw = mapping.view(path);
  if (read_offset > raw.size()) return invalid;
  auto const file   = raw.subspan(static_cast<std::size_t>(read_offset));
  auto const adjust = [&](result<std::vector<Entry>> parsed) -> result<std::vector<Entry>> {
    if (!parsed || read_offset == 0) return parsed;
    for (auto& entry: *parsed) {
      auto const length = entry.compressed ? entry.packed : entry.size;
      if (entry.offset > raw.size() - read_offset || length > raw.size() - read_offset - entry.offset) return invalid;
      entry.offset += read_offset;
    }
    return parsed;
  };
  constexpr std::string_view signature = "ArchiveFile";
  if (!std::ranges::starts_with(file, std::as_bytes(std::span(signature)))) {
    if (!index || index->encoding == IndexEncoding::automatic || index->encoding == IndexEncoding::ph3sx_sp) {
      auto parsed = parse_ph3sx_v130(path, file, index, key);
      if (parsed || (index && index->encoding == IndexEncoding::ph3sx_sp)) return adjust(std::move(parsed));
    }
    if (index && index->encoding != IndexEncoding::automatic && index->encoding != IndexEncoding::ph3sx) return invalid;
    auto entries = parse_ph3sx(path, file, index, key);
    if (entries) return adjust(std::move(entries));
    return adjust(parse_ph3sx_standard(path, file, index, key));
  }
  if (!key.empty() || (index && index->encoding >= IndexEncoding::ph3sx)) return invalid;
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
    auto decoded = decode_table(block, index != nullptr);
    if (!decoded) return invalid;
    storage     = std::move(*decoded);
    table.bytes = storage;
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
      entry.plain_table = !compressed;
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
      index->encoding = page == 932   ? IndexEncoding::cp932
                      : page == 936   ? IndexEncoding::cp936
                      : page == 65001 ? IndexEncoding::utf8
                                      : IndexEncoding::utf16;
    }
    return entries;
  };
  if (index) {
    switch (index->encoding) {
    case IndexEncoding::utf16    : return adjust(parse(table, 0));
    case IndexEncoding::cp932    : return adjust(parse(table, 932));
    case IndexEncoding::cp936    : return adjust(parse(table, 936));
    case IndexEncoding::utf8     : return adjust(parse(table, 65001));
    case IndexEncoding::automatic: break;
    case IndexEncoding::ph3sx_sp :
    case IndexEncoding::ph3sx    : return invalid;
    }
  }
  auto wide = parse(table, 0);
  if (wide) return adjust(std::move(wide));
  auto utf8 = parse(table, 65001);
  if (utf8) return adjust(std::move(utf8));
  narrow = true;
  if (auto japanese = parse(table, 932)) return adjust(std::move(japanese));
  return adjust(parse(table, 936));
}
}  // namespace

auto index_archive(std::string const& path) -> result<std::vector<Entry>> {
  bool narrow{};
  return parse_archive(path, narrow);
}

auto inspect_index(std::string const& path, IndexEncoding encoding, std::string_view key, std::uint64_t read_offset)
  -> result<ArchiveIndex> {
  ArchiveIndex index{encoding, false, {}};
  bool         narrow{};
  auto         entries = parse_archive(path, narrow, &index, key, read_offset);
  if (!entries) return invalid;
  index.entries = std::move(*entries);
  return index;
}

auto Entry::read(std::span<std::byte> target) const -> status {
  if (target.size() != size) return std::unexpected(error::invalid_argument);
  auto source = io::File::reader(io::native_path(path));
  if (!source) return std::unexpected(error::read_failed);
  auto const end = source->size();
  if (!end || offset > *end || (compressed ? packed : size) > *end - offset) return std::unexpected(error::read_failed);
  if (!compressed) {
    if (!source->read_exact(offset, target)) return std::unexpected(error::read_failed);
    if (cipher != Cipher::none) {
      auto base = key_base;
      transform_block(std::as_writable_bytes(target), base, key_step, cipher);
    }
    return {};
  }
  auto const storage = ByteStorage<std::byte>{packed};
  auto const input   = std::span(storage.get(), packed);
  if (!source->read_exact(offset, input)) return invalid;
  if (cipher != Cipher::none) {
    auto base = key_base;
    transform_block(input, base, key_step, cipher);
  }
  return decompress(input, target);
}

auto Entry::decompress(std::span<std::byte const> input, std::span<std::byte> target) const -> status {
  if (input.size() != packed || target.size() != size) return std::unexpected(error::invalid_argument);
  if (packed && unpack(input, target, nullptr, true) == LIBDEFLATE_SUCCESS) return {};
  // Woo may mark a verbatim block as compressed. Equal sizes alone cannot
  // distinguish it from a zlib stream whose Adler-32 trailer was damaged.
  if (!plain_table || cipher != Cipher::none || packed != size) return invalid;
  if (input.size() >= 8) {
    auto const cmf = std::to_integer<std::uint32_t>(input[0]);
    auto const flg = std::to_integer<std::uint32_t>(input[1]);
    if ((cmf & 15u) == 8 && cmf <= 0x78 && (cmf * 256 + flg) % 31 == 0) {
      Decompressor decoder;
      if (!decoder.handle) return std::unexpected(error::read_failed);
      auto const  body = input.subspan(2, input.size() - 6);
      std::size_t consumed{};
      if (
        libdeflate_deflate_decompress_ex(
          decoder.handle, body.data(), body.size(), target.data(), target.size(), &consumed, nullptr
        )
        == LIBDEFLATE_SUCCESS
      )
        return invalid;
    }
  }
  std::ranges::copy(input, target.begin());
  return {};
}

auto Entry::open() const -> result<ByteSource> {
  if (!compressed && cipher == Cipher::none) {
    auto source = ByteSource::file(io::native_path(path).c_str(), {offset, size});
    if (!source.valid() || source.size() != size) return std::unexpected(error::read_failed);
    return source;
  }
  constexpr auto max_i32 = static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max());
  if (size > max_i32 || packed > max_i32 || (compressed && size > packed * 1032)) return invalid;
  std::vector<std::byte> output(size);
  if (auto const s = read(output); !s) return std::unexpected(s.error());
  return ByteSource::owned(std::move(output));
}

namespace {
namespace fs = std::filesystem;

auto fold_path(std::wstring key) -> std::string {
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
        return io::utf8_path(upper);
    }
  }
  return io::utf8_path(key);
}

auto mount_key(std::string const& input) -> std::string {
  auto const   path = io::native_path(input);
  // Use the same absolute Win32 spelling as file opening, including . and ..
  auto         size = GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
  std::wstring key(size, L'\0');
  auto         used = size ? GetFullPathNameW(path.c_str(), size, key.data(), nullptr) : 0;
  if (used && used < size) key.resize(used);
  else key = path;
  return fold_path(std::move(key));
}

// Strip the module by components only for absolute paths. A relative archive
// name already lives in module space, independent of the current directory.
auto archive_relative(fs::path path, std::string_view module) -> fs::path {
  if (path.is_absolute()) {
    if (module.empty()) return {};
    auto const root = fs::path(io::native_path(module)).lexically_normal();
    auto       part = path.begin();
    for (auto const& component: root) {
      if (component.empty()) continue;
      if (part == path.end() || fold_path(component.native()) != fold_path(part->native())) return {};
      ++part;
    }
    fs::path rel;
    for (; part != path.end(); ++part) rel /= *part;
    return rel.empty() ? fs::path(L".") : rel;
  }
  path = path.relative_path();
  if (!path.empty() && *path.begin() == L"..") return {};
  return path;
}

auto entry_full_key(Entry const& e) -> std::string {
  auto const rel =
    (fs::path(io::native_path(e.directory)) / io::native_path(e.name)).lexically_normal().relative_path();
  return fold_path(rel.native());
}
}  // namespace

auto FileSystem::is_mounted(std::string_view path) -> bool {
  std::scoped_lock const lock{mutex_};
  return mounts_.contains(mount_key(std::string{path}));
}

auto
FileSystem::mount(std::string const& path, std::string* conflict, std::string_view module, std::uint64_t read_offset)
  -> result<bool> {
  auto const key = mount_key(path);
  {
    std::scoped_lock const lock{mutex_};
    if (mounts_.contains(key)) return false;
  }
  bool narrow{};
  auto entries = parse_archive(path, narrow, nullptr, {}, read_offset);
  if (!entries) return std::unexpected(entries.error());
  std::string external_base;
  if (!entries->empty() && entries->front().cipher != Cipher::none) {
    auto const root = module.empty() ? io::utf8_path(fs::path{io::native_path(module_path())}.parent_path().native())
                                     : std::string{module};
    auto const relative = archive_relative(fs::path{io::native_path(path)}.lexically_normal(), root);
    // Hosts such as offline compilation may supply their module root only at lookup.
    if (relative.empty() && module.empty()) {
      external_base = io::utf8_path(fs::path{io::native_path(key)}.parent_path().native());
    } else if (relative.has_parent_path()) {
      auto const prefix = io::utf8_path(relative.parent_path().generic_wstring()) + '/';
      for (auto& entry: *entries) entry.directory.insert(0, prefix);
    }
  }
  std::scoped_lock const lock{mutex_};
  if (mounts_.contains(key)) return false;
  auto const full_path = [&](Entry const& e) {
    return external_base.empty() ? entry_full_key(e) : external_base + '\\' + entry_full_key(e);
  };
  for (auto const& e: *entries)
    if (mounted_entries_.contains(full_path(e))) {
      if (conflict) *conflict = e.directory.empty() ? e.name : e.directory + e.name;
      return std::unexpected(error::invalid_argument);
    }
  auto& group_info         = mounts_[key];
  group_info.narrow        = narrow;
  group_info.early_sx      = !entries->empty() && entries->front().cipher == Cipher::nonlinear_sp;
  group_info.external_base = external_base;
  auto const archive_dir   = fs::path{io::native_path(path)}.lexically_normal().parent_path().generic_wstring();
  group_info.base_dir      = archive_dir.empty() ? std::string{} : io::utf8_path(archive_dir) + '/';
  if (narrow) ++narrow_count_;
  auto& names      = group_info.names;
  auto& full_paths = group_info.full_paths;
  group_info.entry_paths.reserve(entries->size());
  for (auto& e: *entries) {
    std::string rel = e.directory.empty() ? e.name : e.directory + e.name;
    std::ranges::replace(rel, '\\', '/');
    group_info.entry_paths.push_back(std::move(rel));
    if (!e.directory.empty()) {
      auto dir = std::filesystem::path(io::native_path(e.directory)).lexically_normal().relative_path();
      if (!dir.has_filename()) dir = dir.parent_path();
      if (!dir.empty()) group_info.directories.insert(fold_path(dir.native()) + '\\');
    }
    auto full_key = full_path(e);
    if (mounted_entries_.insert(full_key).second) full_paths.push_back(std::move(full_key));
    auto  name  = fold_path(io::native_path(e.name));
    auto& group = by_name_[name];
    if (group.empty() || group.back().mount != &group_info) names.push_back(std::move(name));
    group.push_back({std::move(e), &group_info});
  }
  narrow_only_.store(narrow_count_ == mounts_.size());
  return true;
}

auto FileSystem::archive_paths(std::string const& path, bool full) -> std::vector<std::string> {
  auto const             key = mount_key(path);
  std::scoped_lock const lock{mutex_};
  auto const             it = mounts_.find(key);
  if (it == mounts_.end()) return {};
  if (!full) return it->second.entry_paths;
  std::vector<std::string> result;
  result.reserve(it->second.entry_paths.size());
  for (auto const& rel: it->second.entry_paths) result.push_back(it->second.base_dir + rel);
  return result;
}

auto FileSystem::has_v130_archive() -> bool {
  std::scoped_lock const lock{mutex_};
  return std::ranges::any_of(mounts_ | std::views::values, &Mount::early_sx);
}

auto FileSystem::clear() -> bool {
  std::scoped_lock const lock{mutex_};
  if (mounts_.empty()) return false;
  by_name_.clear();
  mounted_entries_.clear();
  mounts_.clear();
  narrow_count_ = 0;
  narrow_only_.store(false);
  return true;
}

auto FileSystem::unmount(std::string const& path) -> bool {
  auto                   key = mount_key(path);
  std::scoped_lock const lock{mutex_};
  auto const             item = mounts_.find(key);
  if (item == mounts_.end()) return false;
  for (auto const& full_key: item->second.full_paths) mounted_entries_.erase(full_key);
  for (auto const& name: item->second.names) {
    if (auto const it = by_name_.find(name); it != by_name_.end()) {
      std::erase_if(it->second, [&](MountedEntry const& e) { return e.mount == &item->second; });
      if (it->second.empty()) by_name_.erase(it);
    }
  }
  if (item->second.narrow) --narrow_count_;
  mounts_.erase(item);
  narrow_only_.store(narrow_count_ != 0 && narrow_count_ == mounts_.size());
  return true;
}

auto FileSystem::has_directory(std::string_view path, std::string_view module) -> bool {
  if (path.empty() || path.contains('\0')) return false;
  auto dir = archive_relative(fs::path(io::native_path(path)).lexically_normal(), module);
  if (!dir.has_filename()) dir = dir.parent_path();
  if (dir.empty() || dir.has_root_path() || *dir.begin() == L"..") return false;
  auto const       prefix = dir == L"." ? std::string{} : fold_path(dir.native()) + '\\';
  std::scoped_lock lock{mutex_};
  for (auto const& [key, group]: mounts_) {
    if (prefix.empty() && !group.names.empty()) return true;
    auto local = std::string_view{prefix};
    if (!module.empty() && !group.external_base.empty()) {
      auto const base = archive_relative(fs::path{io::native_path(group.external_base)}, module);
      if (base.empty()) continue;
      if (base != L".") {
        auto const relative = fold_path(base.native()) + '\\';
        if (relative.starts_with(local)) return true;
        if (!local.starts_with(relative)) continue;
        local.remove_prefix(relative.size());
      }
    }
    auto const it = group.directories.lower_bound(local);
    if (it != group.directories.end() && it->starts_with(local)) return true;
  }
  return false;
}

auto FileSystem::resolve(std::string const& path, std::string_view module) -> result<Entry> {
  auto const input = fs::path(io::native_path(path)).lexically_normal();
  if (!input.has_filename()) return std::unexpected(error::read_failed);
  if (input.is_relative() && !module.empty()) {
    auto const rooted{(fs::path{io::native_path(module)} / input).lexically_normal()};
    if (auto const size{io::file_size(rooted.native())})
      return Entry{.path = io::utf8_path(rooted.native()), .size = *size};
  }
  if (auto const size{io::file_size(input.native())})
    return Entry{.path = io::utf8_path(input.native()), .size = *size};

  auto const             name = input.filename().native();
  std::scoped_lock const lock{mutex_};
  auto const             it = by_name_.find(fold_path(name));
  if (it == by_name_.end()) return std::unexpected(error::read_failed);
  // Woo accepts a unique basename irrespective of the requested directory.
  if (it->second.size() == 1 && it->second.front().cipher == Cipher::none) return it->second.front();

  bool const unrooted = input.is_absolute() && module.empty();
  auto const rel      = unrooted ? input.relative_path() : archive_relative(input, module);
  if (rel.empty()) return std::unexpected(error::read_failed);
  auto const   folded = fold_path(rel.native());
  Entry const* exact{};
  Entry const* suffix{};
  std::size_t  longest{};
  for (auto const& e: it->second) {
    auto const candidate =
      (fs::path(io::native_path(e.directory)) / io::native_path(e.name)).lexically_normal().relative_path();
    if (e.cipher != Cipher::none && !module.empty()) {
      auto const& base = e.mount->external_base;
      if (!base.empty()) {
        auto const local = archive_relative(fs::path{io::native_path(base)} / candidate, module);
        if (!local.empty() && fold_path(local.native()) == folded) return e;
        continue;
      }
    }
    if (candidate == rel) return e;
    auto const key = fold_path(candidate.native());
    if (key == folded && !exact) exact = &e;
    if (e.cipher != Cipher::none) continue;
    // Without a module root, retain Woo's case-sensitive basename for suffix lookups.
    if (unrooted && candidate.filename() != input.filename()) continue;
    if (
      key.size() > longest
      && folded.size() > key.size()
      && folded.ends_with(key)
      && folded[folded.size() - key.size() - 1] == '\\'
    ) {
      suffix  = &e;
      longest = key.size();
    }
  }
  if (exact) return *exact;
  if (suffix) return *suffix;
  return std::unexpected(error::read_failed);
}

auto FileSystem::open(std::string const& path, std::string_view module) -> result<ByteSource> {
  auto const entry = resolve(path, module);
  if (!entry) return std::unexpected(entry.error());
  return entry->open();
}

auto split_path(std::string_view path) noexcept -> PathParts {
  std::size_t off{};
  if (path.size() >= 2 && path[1] == ':') {
    off = 2;
  } else if (path.starts_with("\\\\") || path.starts_with("//")) {
    auto const server_end = path.find_first_of("/\\", 2);
    if (server_end == path.npos) off = path.size();
    else {
      auto const share_end = path.find_first_of("/\\", server_end + 1);
      off                  = share_end == path.npos ? path.size() : share_end;
    }
  }
  auto const drive = path.substr(0, off);
  auto const tail  = path.substr(off);
  auto const slash = tail.find_last_of("/\\");
  auto const start = slash == tail.npos ? 0 : slash + 1;
  auto const dir   = tail.substr(0, start);
  auto const file  = tail.substr(start);
  auto const dot   = file.rfind('.');
  auto const name  = dot == file.npos ? file : file.substr(0, dot);
  auto const ext   = dot == file.npos ? std::string_view{} : file.substr(dot);
  return {drive, dir, name, ext};
}

auto module_path() -> std::string {
  std::wstring path(MAX_PATH, L'\0');
  for (;;) {
    DWORD const n = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (n == 0) return {};
    if (n < path.size()) {
      path.resize(n);
      return io::utf8_path(path);
    }
    if (path.size() >= 32768) return {};
    path.resize(path.size() * 2);
  }
}

auto canonicalize_path(std::string_view input) -> std::string {
  std::string normalized(input);
  std::ranges::replace(normalized, '/', '\\');
  std::string_view path = normalized;
  std::string      prefix;
  std::size_t      pos = 0;
  if (path.starts_with("\\\\")) {
    pos = 2;
    for (int n = 0; n < 2 && pos < path.size(); ++n) {
      auto const next = path.find('\\', pos);
      pos             = next == path.npos ? path.size() : next + 1;
    }
    prefix = path.substr(0, pos);
  } else if (path.size() >= 2 && path[1] == ':') {
    prefix = path.substr(0, path.size() > 2 && path[2] == '\\' ? 3 : 2);
    pos    = prefix.size();
  } else if (!path.empty() && path[0] == '\\') {
    prefix = "\\";
    pos    = 1;
  }
  std::vector<std::string_view> parts;
  while (pos < path.size()) {
    auto const next = path.find('\\', pos);
    auto const end  = next == path.npos ? path.size() : next;
    auto const seg  = path.substr(pos, end - pos);
    if (seg == "..") {
      if (!parts.empty()) parts.pop_back();
      else if (prefix.empty() || (prefix.size() == 2 && prefix[1] == ':')) prefix = "\\";
    } else if (seg != ".") parts.push_back(seg);
    if (next == path.npos) break;
    pos = next + 1;
  }
  std::string res = prefix;
  for (std::size_t i = 0; i < parts.size(); ++i) {
    if (i > 0) res += '\\';
    res += parts[i];
  }
  if (!path.empty() && path.back() == '\\' && (res.empty() || res.back() != '\\')) res += '\\';
  return res.empty() ? std::string("\\") : res;
}

auto write_file_atomic(std::string_view path, std::span<std::byte const> bytes, bool durable) -> bool {
  if (path.empty() || bytes.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) return false;
  return io::atomic_write(io::native_path(path), bytes, durable).has_value();
}

auto read_file_bytes(std::string_view path, std::size_t min_size) -> result<std::vector<std::byte>> {
  if (path.empty()) return std::unexpected(error::invalid_argument);
  auto file = io::File::reader(io::native_path(path));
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
    if (unpack(src, target, nullptr, true) != LIBDEFLATE_SUCCESS) return invalid;
    return out;
  }
  std::size_t            cap = src.size() > max_bytes / 4u ? max_bytes : std::ranges::max(src.size() * 4u, 64uz);
  std::vector<std::byte> out;
  for (;;) {
    out.resize(cap);
    auto const rc = unpack(src, out, &actual, true);
    if (rc == LIBDEFLATE_SUCCESS) {
      out.resize(actual);
      return out;
    }
    if (rc != LIBDEFLATE_INSUFFICIENT_SPACE || cap >= max_bytes) return invalid;
    cap = cap > max_bytes / 2u ? max_bytes : cap * 2u;
  }
}

auto create_directories(std::string_view path) -> bool { return io::directories(io::native_path(path)); }
}  // namespace engine::vfs
