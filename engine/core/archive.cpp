module dnc.engine.core.archive;
import std;
import dnc.engine.core.directory;
import dnc.engine.core.vfs;
import dnc.engine.asset.unicode;
import dnc.vendor.deflate;

namespace chrono = std::chrono;
namespace ranges = std::ranges;

namespace engine::archive {
namespace {
static_assert(std::to_underlying(Format::auto_detect) == std::to_underlying(vfs::IndexEncoding::automatic));
static_assert(std::to_underlying(Format::classic_utf16) == std::to_underlying(vfs::IndexEncoding::utf16));
static_assert(std::to_underlying(Format::classic_cp932) == std::to_underlying(vfs::IndexEncoding::cp932));
static_assert(std::to_underlying(Format::classic_cp936) == std::to_underlying(vfs::IndexEncoding::cp936));
static_assert(std::to_underlying(Format::ph3sx) == std::to_underlying(vfs::IndexEncoding::ph3sx));
static_assert(std::to_underlying(Format::utf8) == std::to_underlying(vfs::IndexEncoding::utf8));
namespace fs                        = std::filesystem;
using Buffer                        = std::vector<std::byte>;
constexpr auto          invalid     = std::unexpected(error::invalid_argument);
constexpr auto          corrupt     = std::unexpected(error::invalid_stream);
constexpr auto          failed      = std::unexpected(error::read_failed);
constexpr auto          cancelled   = std::unexpected(error::cancelled);
constexpr auto          unwritable  = std::unexpected(error::write_failed);
constexpr std::uint64_t limit       = std::numeric_limits<std::int32_t>::max();
constexpr std::size_t   header_size = 20;
static_assert(std::endian::native == std::endian::little);

auto absolute_path(std::string const& path) -> fs::path {
  if (io::native_path(path).empty() || path.contains('\0')) return {};
  // Keep a normal drive or UNC root for lexical operations. Win32 I/O restores the extended prefix.
  if (path.starts_with("\\\\?\\UNC\\")) return absolute_path("\\\\" + path.substr(8));
  if (path.starts_with("\\\\?\\")) {
    if (path.size() < 7 || path[5] != ':' || path[6] != '\\') return {};
    return absolute_path(path.substr(4));
  }
  if (path.starts_with("\\\\.\\")) return {};
  std::error_code ec;
  auto            full = fs::absolute(fs::path(io::native_path(path)), ec).lexically_normal();
  if (ec) return {};
  if (!full.has_filename() && full.has_relative_path()) full = full.parent_path();
  return full;
}

auto component(std::string_view s) -> bool {
  if (
    s.empty()
    || io::native_path(s).size() > 255
    || s == "."
    || s == ".."
    || s.back() == '.'
    || s.back() == ' '
    || s.find_first_of("\\/:*?\"<>|") != s.npos
    || ranges::any_of(s, [](unsigned char c) { return c < 32; })
  )
    return false;
  auto stem = s.substr(0, s.find('.'));
  while (stem.ends_with(' ')) stem.remove_suffix(1);
  auto const key = folded(std::string(stem));
  if (key == "CON" || key == "PRN" || key == "AUX" || key == "NUL" || key == "CONIN$" || key == "CONOUT$") return false;
  if (!key.starts_with("COM") && !key.starts_with("LPT")) return true;
  auto const suffix = std::string_view{key}.substr(3);
  return !(
    suffix == "¹"
    || suffix == "²"
    || suffix == "³"
    || (suffix.size() == 1 && suffix.front() >= '0' && suffix.front() <= '9')
  );
}

auto valid(std::string_view dir, std::string_view name) -> bool {
  if (
    !component(name)
    || io::native_path(dir).size() + io::native_path(name).size() > 32767
    || !text::from_utf8(dir)
    || !text::from_utf8(name)
  )
    return false;
  while (!dir.empty()) {
    auto const sep = dir.find('/');
    if (sep == dir.npos || !component(dir.substr(0, sep))) return false;
    dir.remove_prefix(sep + 1);
  }
  return true;
}

struct Paths {
  std::unordered_set<std::string> files, dirs;

  auto add(std::string const& dir, std::string const& name) -> bool {
    if (!valid(dir, name)) return false;
    auto key = folded(dir + name);
    if (key.empty() || dirs.contains(key) || !files.insert(key).second) return false;
    for (auto pos = key.find('/'); pos != key.npos; pos = key.find('/', pos + 1)) {
      auto prefix = key.substr(0, pos);
      if (files.contains(prefix)) return false;
      dirs.insert(std::move(prefix));
    }
    return true;
  }
};

auto same_file(fs::path const& a, fs::path const& b) -> bool {
  std::error_code ec;
  bool const      same = fs::equivalent(io::extended_path(a.native()), io::extended_path(b.native()), ec);
  return same || ec || folded(io::utf8_path(a.native())) == folded(io::utf8_path(b.native()));
}

struct Parents {
  std::map<fs::path, file_owner> pins;

  auto ensure(fs::path const& path, bool create) -> bool {
    if (path.empty()) return false;
    fs::path current = path.root_path();
    for (auto const& part: path.relative_path()) {
      current /= part;
      if (pins.contains(current)) continue;
      if (create && kind(current.native()) == Kind::missing && !io::directories(current.native())) return false;
      auto pin = pin_directory(current.native());
      if (!pin) return false;
      pins.emplace(current, std::move(pin));
    }
    return true;
  }
};

struct Temporary {
  io::Path path;
  io::File file;

  ~Temporary() {
    if (path.empty()) return;
    file = {};
    std::error_code ec;
    fs::remove(io::extended_path(path), ec);
  }

  auto open(fs::path const& parent) -> bool {
    static std::atomic_uint64_t serial{};
    for (int attempt = 0; attempt < 4; ++attempt) {
      auto const tick    = chrono::steady_clock::now().time_since_epoch().count();
      auto       name    = (parent / std::format(".dnc-{}-{}.tmp", tick, ++serial)).native();
      auto       created = io::File::create(name);
      if (!created) continue;
      path = std::move(name);
      file = std::move(*created);
      return true;
    }
    return false;
  }

  auto write(std::uint64_t pos, io::Bytes data, std::stop_token const& stop) -> bool {
    while (!data.empty()) {
      auto const n = ranges::min(data.size(), 4uz << 20u);
      if (stop.stop_requested() || !file.write(pos, data.first(n))) return false;
      pos += n;
      data = data.subspan(n);
    }
    return !stop.stop_requested();
  }

  auto commit(fs::path const& dest, bool overwrite, bool durable, std::stop_token const& stop) -> bool {
    if (stop.stop_requested() || (durable && !file.flush()) || !file.close()) return false;
    auto const type = kind(dest.native());
    if (type != Kind::missing && (type != Kind::file || !overwrite)) return false;
    if (stop.stop_requested() || !publish(path, dest.native(), overwrite, durable)) return false;
    path.clear();
    return true;
  }
};

// Workers keep at most one pending block each. The ordered section makes output independent of scheduling.
struct Batch {
  Progress                progress;
  std::stop_token         stop;
  progress_callback       callback;
  std::atomic_size_t      next{};
  std::atomic_bool        aborted{};
  error                   reason{error::cancelled};
  std::size_t             failed_index{};
  std::mutex              mutex;
  std::condition_variable ready;

  Batch(std::size_t count, std::stop_token token, progress_callback cb):
    progress{0, count}, stop(std::move(token)), callback(cb) {}

  auto cancelled() const -> bool { return aborted || stop.stop_requested(); }

  auto finish(std::uint64_t bytes) -> void {
    ++progress.completed_items;
    progress.completed_bytes += bytes;
    callback(progress);
  }

  auto ordered(std::size_t i, PackInput const& item, auto write) -> bool {
    std::unique_lock lock{mutex};
    ready.wait(lock, [&] { return cancelled() || progress.completed_items == i; });
    if (cancelled() || !write()) return false;
    finish(item.size);
    ready.notify_all();
    return true;
  }

  auto run(unsigned threads, auto make_worker) -> status {
    callback(progress);
    unsigned const n =
      ranges::clamp(threads ? threads : ranges::min(8u, std::thread::hardware_concurrency()), 1u, 32u);
    std::vector<std::jthread> workers;
    for (unsigned j = 0; j < n && j < progress.total_items && !cancelled(); ++j)
      workers.emplace_back([&] {
        auto work = make_worker();
        while (!cancelled()) {
          auto const i = next.fetch_add(1);
          if (i >= progress.total_items) break;
          if (auto outcome = work(i); !outcome) {
            std::scoped_lock lock{mutex};
            if (!aborted) {
              reason       = outcome.error();
              failed_index = i;
              aborted      = true;
            }
            break;
          }
        }
        ready.notify_all();
      });
    workers.clear();
    if (aborted) return std::unexpected(reason);
    if (stop.stop_requested() || progress.completed_items != progress.total_items)
      return std::unexpected(error::cancelled);
    return {};
  }
};

auto media(std::string const& name) -> bool {
  static constexpr std::array<std::string_view, 10> types{
    ".JPG", ".JPEG", ".PNG", ".WEBP", ".OGG", ".MP3", ".WAV", ".FLAC", ".ZIP", ".7Z"
  };
  auto const dot = name.rfind('.');
  return dot != name.npos && ranges::contains(types, folded(name.substr(dot)));
}

auto compressor(int level) {
  return std::unique_ptr<libdeflate_compressor, decltype(&libdeflate_free_compressor)>(
    libdeflate_alloc_compressor(level), libdeflate_free_compressor
  );
}

auto append(Buffer& out, io::Bytes data) -> void { out.insert(out.end(), data.begin(), data.end()); }

auto number(Buffer& out, std::uint64_t value) -> void {
  auto word = static_cast<std::uint32_t>(value);
  append(out, std::as_bytes(std::span(&word, 1)));
}

struct TableWord {
  std::size_t   position;
  std::uint64_t value;
};

auto patch(Buffer& out, TableWord field) -> void {
  auto const [pos, value] = field;
  auto word               = std::bit_cast<std::array<std::byte, 4>>(static_cast<std::uint32_t>(value));
  ranges::copy(word, out.begin() + static_cast<std::ptrdiff_t>(pos));
}

auto encode(Buffer& table, std::string const& value, Format format) -> bool {
  if (format == Format::utf8) {
    number(table, value.size());
    append(table, std::as_bytes(std::span(value)));
    return true;
  }
  auto const decoded = text::from_utf8(value);
  if (!decoded) return false;
  auto const& native = *decoded;
  if (format == Format::classic_utf16 || value.empty()) {
    if constexpr (sizeof(wchar_t) == 2) {
      number(table, native.size());
      append(table, std::as_bytes(std::span(native)));
    } else {
      auto units = fs::path{value}.u16string();
      number(table, units.size());
      append(table, std::as_bytes(std::span(units)));
    }
  } else {
    unsigned const page  = format == Format::classic_cp932 ? 932u : 936u;
    auto           bytes = text::to_codepage(native, page);
    if (bytes.empty() || text::decode_ansi(bytes, page) != native) return false;
    number(table, bytes.size());
    append(table, std::as_bytes(std::span(bytes)));
  }
  return true;
}
}  // namespace

auto inspect(std::string const& path, Format format, std::string_view key, std::uint64_t read_offset)
  -> result<ArchiveSummary> {
  if (io::native_path(path).empty() || path.contains('\0') || format > Format::ph3sx_sp) return invalid;
  auto index = vfs::inspect_index(path, static_cast<vfs::IndexEncoding>(format), key, read_offset);
  if (!index) return corrupt;
  ArchiveSummary summary;
  summary.format           = static_cast<Format>(index->encoding);
  summary.compressed_table = index->compressed_table;
  Paths paths;
  summary.entries.reserve(index->entries.size());
  for (auto& e: index->entries) {
    if (!paths.add(e.directory, e.name)) return corrupt;
    summary.total_raw_bytes    += e.size;
    summary.total_stored_bytes += e.compressed ? e.packed : e.size;
    summary.entries.push_back(
      {std::move(e.directory),
       std::move(e.name),
       e.size,
       e.packed,
       e.offset,
       e.compressed ? Compression::zlib : Compression::none}
    );
  }
  return summary;
}

auto collect_inputs(std::span<std::string const> paths, std::vector<PackInput>& out, std::size_t* skipped) -> status {
  std::map<std::string, PackInput> items;
  std::unordered_set<std::string>  names;
  std::size_t                      ignored{};
  for (auto const& path: paths) {
    auto root = absolute_path(path);
    if (root.empty()) return invalid;
    using Node = std::pair<fs::path, std::string>;
    std::vector<Node> stack;
    stack.emplace_back(std::move(root), std::string{});
    while (!stack.empty()) {
      auto [current, dir] = std::move(stack.back());
      stack.pop_back();
      auto const type = kind(current.native());
      if (type == Kind::link) {
        ++ignored;
        continue;
      }
      auto name = io::utf8_path(current.filename().native());
      if (type == Kind::directory) {
        if (!name.empty()) dir += name + "/";
        auto names_in_dir = io::list_directory(io::utf8_path(current.native()));
        if (!names_in_dir) return failed;
        for (auto const& child: *names_in_dir) stack.emplace_back(current / io::native_path(child.name), dir);
        continue;
      }
      if (type != Kind::file || !valid(dir, name)) return invalid;
      auto key = dir + name;
      if (!names.insert(folded(key)).second) {
        ++ignored;
        continue;
      }
      auto const size = io::file_size(current.native());
      if (!size || *size > limit) return failed;
      items.emplace(key, PackInput{io::utf8_path(current.native()), std::move(dir), std::move(name), *size});
    }
  }
  out.clear();
  out.reserve(items.size());
  for (auto& item: items) out.push_back(std::move(item.second));
  if (skipped) *skipped = ignored;
  return {};
}

auto pack(
  std::string const&         output_path,
  std::span<PackInput const> inputs,
  PackOptions const&         options,
  std::stop_token            stop,
  progress_callback          callback
) -> status {
  if (stop.stop_requested()) return cancelled;
  auto write_error = [&] { return stop.stop_requested() ? cancelled : unwritable; };
  auto dest        = absolute_path(output_path);
  if (
    dest.empty()
    || inputs.empty()
    || inputs.size() > limit / 28
    || options.format == Format::auto_detect
    || options.format > Format::ph3sx_sp
    || options.compression_level < 1
    || options.compression_level > 12
  )
    return invalid;
  bool const sp = options.format == Format::ph3sx_sp;
  bool const sx = sp || options.format == Format::ph3sx;
  if (options.read_offset > limit || (options.read_offset && !sx)) return invalid;
  auto const keys   = sp ? vfs::v130_keys(options.key) : vfs::ph3sx_keys(options.key);
  auto const cipher = sp ? vfs::Cipher::nonlinear_sp : vfs::Cipher::linear;
  if (!sx && !options.key.empty()) return invalid;
  auto const existing = kind(dest.native());
  Parents    parents;
  if ((existing != Kind::missing && existing != Kind::file) || !parents.ensure(dest.parent_path(), false))
    return invalid;

  Batch                    batch(inputs.size(), stop, callback);
  Paths                    paths;
  Buffer                   table;
  std::vector<std::size_t> fields;
  for (auto const& item: inputs) {
    if (stop.stop_requested()) return cancelled;
    if (
      item.size > limit
      || !paths.add(item.directory, item.name)
      || item.source_path.empty()
      || item.source_path.contains('\0')
      || (existing == Kind::file && same_file(dest, io::native_path(item.source_path)))
    )
      return invalid;
    batch.progress.total_bytes += item.size;
    auto const start            = table.size();
    number(table, 0);
    if (sx) {
      auto const path = item.directory + item.name;
      if (sp && !encode(table, item.directory, Format::classic_utf16)) return invalid;
      if (!encode(table, sp ? item.name : path, Format::classic_utf16)) return invalid;
      fields.push_back(table.size());
      table.push_back(std::byte{});
      number(table, item.size);
      number(table, item.size);
      number(table, 0);
      auto const hash = vfs::fnv1a(std::format("{}{}", path, item.size ^ 0xe54f077au));
      table.push_back(
        static_cast<std::byte>(sp ? (~static_cast<unsigned>(keys.step) & 0x56u) : ((hash >> 24u) ^ 0x4au))
      );
      table.push_back(
        static_cast<std::byte>(sp ? (~static_cast<unsigned>(keys.base) & 0xadu) : (((hash >> 16u) & 0xffu) ^ 0xebu))
      );
      patch(table, {.position = start, .value = table.size() - start - 4});
      if (table.size() > (256uz << 20u)) return invalid;
      continue;
    }
    if (!encode(table, item.directory, options.format) || !encode(table, item.name, options.format)) return invalid;
    fields.push_back(table.size());
    number(table, 0);
    number(table, item.size);
    number(table, 0);
    number(table, 0);
    patch(table, {.position = start, .value = table.size() - start - 4});
    if (table.size() > limit - header_size || (options.compress_table && table.size() > (256uz << 20u))) return invalid;
  }

  Temporary payload;
  if (!payload.open(dest.parent_path())) return write_error();
  std::uint64_t              pos = sp ? 20 : sx ? 28 : options.compress_table ? 0 : header_size + table.size();
  std::vector<std::uint64_t> offsets(inputs.size());
  auto                       outcome = batch.run(options.threads, [&] {
    return [&, codec = compressor(options.compression_level), buffer = Buffer{}](std::size_t i) mutable -> status {
      auto const& item = inputs[i];
      auto        src  = map_input(io::native_path(item.source_path), item.size);
      if (!src.owner || !codec) return failed;
      auto data = src.data;
      if (
        item.size
        && (!sx || item.size >= (sp ? 0x80u : 0x100u))
        && !(options.skip_media_compression && media(item.name))
      ) {
        buffer.resize(data.size());
        auto n = libdeflate_zlib_compress(codec.get(), data.data(), data.size(), buffer.data(), buffer.size());
        if (n && n < item.size && item.size <= 1032 * n) {
          if (sx) {
            table[fields[i]] = std::byte{1};
            patch(table, {.position = fields[i] + 5, .value = n});
          } else {
            patch(table, {.position = fields[i], .value = 1});
            patch(table, {.position = fields[i] + 8, .value = n});
          }
          data = io::Bytes(buffer).first(n);
        }
      }
      if (sx && !data.empty()) {
        if (data.data() != buffer.data()) buffer.assign(data.begin(), data.end());
        auto base  = std::to_integer<std::uint8_t>(table[fields[i] + 13]);
        auto block = std::span(buffer).first(data.size());
        vfs::transform_block(block, base, std::to_integer<std::uint8_t>(table[fields[i] + 14]), cipher);
        data = block;
      }
      bool const written = batch.ordered(i, item, [&] {
        if (data.size() > limit - pos || !payload.write(options.read_offset + pos, data, stop)) return false;
        offsets[i] = pos;
        pos       += data.size();
        return true;
      });
      if (!written) return write_error();
      return {};
    };
  });
  if (!outcome) return outcome;

  Buffer header;
  if (sx) {
    for (std::size_t i = 0; i < inputs.size(); ++i) patch(table, {.position = fields[i] + 9, .value = offsets[i]});
    auto codec = compressor(options.compression_level);
    if (!codec) return failed;
    Buffer compressed(libdeflate_zlib_compress_bound(codec.get(), table.size()));
    auto   n = libdeflate_zlib_compress(codec.get(), table.data(), table.size(), compressed.data(), compressed.size());
    if (!n || n > limit - pos || n > (256uz << 20u)) return failed;
    compressed.resize(n);
    constexpr std::string_view signature{"DNHARC\0\0", 8};
    append(header, std::as_bytes(std::span(signature)));
    constexpr std::uint64_t version{0x26d0010004000001ULL};
    if (!sp) append(header, std::as_bytes(std::span(&version, 1)));
    number(header, inputs.size());
    number(header, pos);
    number(header, n);
    auto [base, step] = keys;
    vfs::transform_block(header, base, step, cipher);
    vfs::transform_block(compressed, base, step, cipher);
    if (
      !payload.write(options.read_offset, header, stop)
      || !payload.write(options.read_offset + pos, compressed, stop)
      || !payload.commit(dest, true, true, stop)
    )
      return write_error();
    return {};
  }
  constexpr std::string_view magic = "ArchiveFile";
  append(header, std::as_bytes(std::span(magic)));
  number(header, inputs.size());
  header.push_back(static_cast<std::byte>(options.compress_table));
  auto rebase = [&](std::size_t base) {
    for (std::size_t i = 0; i < inputs.size(); ++i)
      patch(table, {.position = fields[i] + 12, .value = offsets[i] + base});
  };
  if (!options.compress_table) {
    rebase(0);
    number(header, 0);
    if (
      !payload.write(options.read_offset, header, stop)
      || !payload.write(header_size, table, stop)
      || !payload.commit(dest, true, true, stop)
    )
      return write_error();
    return {};
  }

  // Absolute offsets affect the encoded length. Grow the reserved index only when
  // necessary, leaving a small gap before the first block if the size shrinks.
  if (!payload.file.close()) return write_error();
  auto codec = compressor(options.compression_level);
  if (!codec) return failed;
  Buffer      compressed(libdeflate_zlib_compress_bound(codec.get(), table.size()));
  std::size_t reserved{}, used{};
  for (unsigned attempt = 0;; ++attempt) {
    if (stop.stop_requested()) return cancelled;
    if (header_size + reserved > limit - pos) return invalid;
    rebase(header_size + reserved);
    used = libdeflate_zlib_compress(codec.get(), table.data(), table.size(), compressed.data(), compressed.size());
    if (!used || table.size() > used * 1032) return failed;
    if (used <= reserved) break;
    reserved = attempt == 0 ? used : attempt < 4 ? used + 64 : compressed.size();
  }
  number(header, used);
  Temporary result_file;
  auto      src = map_input(payload.path, pos);
  if (!src.owner) return failed;
  if (
    !result_file.open(dest.parent_path())
    || !result_file.write(0, header, stop)
    || !result_file.write(header_size, io::Bytes(compressed).first(used), stop)
  )
    return write_error();
  if (reserved > used && !result_file.write(header_size + used, Buffer(reserved - used), stop)) return write_error();
  if (!result_file.write(header_size + reserved, src.data, stop) || !result_file.commit(dest, true, true, stop))
    return write_error();
  return {};
}

namespace {
auto process(
  std::string const&           path,
  Format                       format,
  unsigned                     threads,
  std::stop_token              stop,
  progress_callback            callback,
  std::span<std::size_t const> selected,
  fs::path const&              root,
  bool                         overwrite,
  std::string*                 failed_entry,
  std::string_view             key,
  std::uint64_t                read_offset
) -> result<VerifyReport> {
  if (stop.stop_requested()) return cancelled;
  if (io::native_path(path).empty() || path.contains('\0') || format > Format::ph3sx_sp) return invalid;
  auto length = io::file_size(io::native_path(path));
  if (!length) return failed;
  if (read_offset > *length || *length - read_offset > limit) return corrupt;
  auto file = map_input(io::native_path(path), *length);
  if (!file.owner) return failed;
  auto summary = vfs::inspect_index(path, static_cast<vfs::IndexEncoding>(format), key, read_offset);
  if (!summary) return corrupt;
  auto const& entries = summary->entries;
  Paths       paths;
  for (auto const& entry: entries) {
    auto const stored = entry.compressed ? entry.packed : entry.size;
    if (
      entry.offset > file.data.size()
      || stored > file.data.size() - entry.offset
      || !paths.add(entry.directory, entry.name)
    )
      return corrupt;
  }
  Batch                 batch(selected.empty() ? entries.size() : selected.size(), stop, callback);
  auto                  index = [&](std::size_t i) { return selected.empty() ? i : selected[i]; };
  std::vector<bool>     seen(entries.size());
  Parents               parents;
  std::vector<fs::path> outputs;
  for (std::size_t i = 0; i < batch.progress.total_items; ++i) {
    auto const j = index(i);
    if (stop.stop_requested()) return cancelled;
    if (j >= entries.size() || seen[j]) return invalid;
    seen[j]                     = true;
    auto const& entry           = entries[j];
    batch.progress.total_bytes += entry.size;
    if (root.empty()) continue;
    auto target   = (root / io::native_path(entry.directory + entry.name)).lexically_normal();
    auto relative = target.lexically_relative(root);
    if (relative.empty() || relative.is_absolute() || *relative.begin() == "..") return invalid;
    if (!parents.ensure(target.parent_path(), true)) return unwritable;
    auto const type = kind(target.native());
    if (type != Kind::missing && (type != Kind::file || !overwrite || same_file(target, io::native_path(path))))
      return invalid;
    outputs.push_back(std::move(target));
  }
  auto outcome = batch.run(threads, [&] {
    return [&, buffer = Buffer{}, decrypted = Buffer{}](std::size_t i) mutable -> status {
      auto const& entry      = entries[index(i)];
      bool const  compressed = entry.compressed;
      auto const  stored     = compressed ? entry.packed : entry.size;
      if (
        entry.offset > file.data.size()
        || stored > file.data.size() - entry.offset
        || !std::in_range<std::size_t>(entry.size)
      )
        return corrupt;
      auto data = file.data.subspan(static_cast<std::size_t>(entry.offset), static_cast<std::size_t>(stored));
      if (entry.cipher != vfs::Cipher::none) {
        decrypted.assign_range(data);
        auto base = entry.key_base;
        vfs::transform_block(decrypted, base, entry.key_step, entry.cipher);
        data = decrypted;
      }
      if (compressed) {
        buffer.resize(static_cast<std::size_t>(entry.size));
        if (auto rc = entry.decompress(data, buffer); !rc) return rc;
        data = buffer;
      }
      if (!root.empty()) {
        auto const& target = outputs[i];
        Temporary   temp;
        if (
          batch.cancelled()
          || !temp.open(target.parent_path())
          || !temp.write(0, data, stop)
          || batch.cancelled()
          || !temp.commit(target, overwrite, false, stop)
        )
          return stop.stop_requested() ? cancelled : unwritable;
      }
      std::scoped_lock lock{batch.mutex};
      batch.finish(entry.size);
      return {};
    };
  });
  if (!outcome) {
    if (failed_entry && batch.aborted && outcome.error() != error::cancelled) {
      auto const& entry = entries[index(batch.failed_index)];
      *failed_entry     = entry.directory + entry.name;
    }
    return std::unexpected(outcome.error());
  }
  return VerifyReport{static_cast<std::size_t>(batch.progress.completed_items), batch.progress.completed_bytes};
}
}  // namespace

auto unpack(
  Extraction                   source,
  std::span<std::size_t const> selected,
  UnpackOptions const&         options,
  std::stop_token              stop,
  progress_callback            callback
) -> status {
  auto root = absolute_path(source.directory);
  if (root.empty()) return invalid;
  auto report = process(
    source.archive,
    options.format,
    options.threads,
    std::move(stop),
    callback,
    selected,
    root,
    options.overwrite,
    nullptr,
    options.key,
    options.read_offset
  );
  if (!report) return std::unexpected(report.error());
  return {};
}

auto verify(
  std::string const& path,
  Format             format,
  unsigned           threads,
  std::stop_token    stop,
  progress_callback  callback,
  std::string*       failed_entry,
  std::string_view   key,
  std::uint64_t      read_offset
) -> result<VerifyReport> {
  if (failed_entry) failed_entry->clear();
  return process(path, format, threads, std::move(stop), callback, {}, {}, false, failed_entry, key, read_offset);
}
}  // namespace engine::archive
