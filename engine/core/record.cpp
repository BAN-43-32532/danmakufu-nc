module dnc.engine.core.record;
import std;
import dnc.engine.platform.target;
import dnc.engine.core.callback;
import dnc.vendor.deflate;
import dnc.engine.core.directory;
import dnc.engine.core.type;
import dnc.engine.asset.unicode;

namespace fs     = std::filesystem;
namespace ranges = std::ranges;
namespace views  = std::views;

namespace engine::record {
struct WriteQueue::Impl {
  struct Write {
    io::Path               path;
    std::vector<std::byte> data;
    bool                   durable{};
  };

  std::mutex               gate;
  std::condition_variable  wake;
  std::deque<Write>        pending;
  io::Path                 active;
  std::atomic<std::size_t> count{};
  bool                     closing{};
  std::jthread             worker;

  static auto normalize(std::string_view name) -> io::Path {
    std::error_code ec;
    auto const      path = fs::absolute(io::native_path(name), ec);
    if (ec) return {};
    return path.lexically_normal().native();
  }

  auto run() -> void {
    std::unique_lock lock{gate};
    for (;;) {
      wake.wait(lock, [&] { return closing || !pending.empty(); });
      if (pending.empty()) return;
      auto item = std::move(pending.front());
      pending.pop_front();
      active = item.path;
      lock.unlock();
      ++count;
      if (!io::atomic_write(item.path, item.data, item.durable))
        io::diagnostic(std::format("CommonData write failed: {}\n", io::utf8_path(item.path)));
      lock.lock();
      active.clear();
      wake.notify_all();
    }
  }

  ~Impl() {
    {
      std::scoped_lock lock{gate};
      closing = true;
    }
    wake.notify_all();
  }
};

WriteQueue::WriteQueue(): impl_{std::make_unique<Impl>()} {}

WriteQueue::~WriteQueue() = default;

auto WriteQueue::submit(std::string_view path, Bytes data, bool durable) -> bool {
  if (path.empty() || path.contains('\0')) return false;
  auto name = Impl::normalize(path);
  if (name.empty()) return false;
  auto&      state = *impl_;
  auto const bytes = std::as_bytes(data);
  if constexpr (target::browser) {
    ++state.count;
    return io::atomic_write(name, bytes, durable).has_value();
  }
  Impl::Write next{
    .path = std::move(name), .data = {bytes.begin(), bytes.end()},
         .durable = durable
  };
  std::unique_lock lock{state.gate};
  if (!state.worker.joinable()) state.worker = std::jthread{[&state] { state.run(); }};
  // Bound bursts across distinct paths without reordering writes across files.
  state.wake.wait(lock, [&] { return state.pending.size() < 128 || state.pending.back().path == next.path; });
  if (!state.pending.empty() && state.pending.back().path == next.path) state.pending.back() = std::move(next);
  else state.pending.push_back(std::move(next));
  state.wake.notify_all();
  return true;
}

auto WriteQueue::wait(std::string_view path) -> void {
  auto const name = Impl::normalize(path);
  if (name.empty()) return;
  std::unique_lock lock{impl_->gate};
  impl_->wake.wait(lock, [&] {
    return impl_->active != name && ranges::find(impl_->pending, name, &Impl::Write::path) == impl_->pending.end();
  });
}

auto WriteQueue::drain() -> void {
  std::unique_lock lock{impl_->gate};
  impl_->wake.wait(lock, [&] { return impl_->active.empty() && impl_->pending.empty(); });
}

auto WriteQueue::writes() const noexcept -> std::size_t { return impl_->count.load(); }

namespace {
constexpr std::size_t bound = std::numeric_limits<int>::max();
static_assert(
  sizeof(int) == 4 && sizeof(bool) == 1 && sizeof(char16_t) == 2 && std::endian::native == std::endian::little
);
using E = RecordEntry;

struct Reader {
  Bytes rest;

  template<class T>
  requires std::is_trivially_copyable_v<T> auto take(T& target) noexcept -> bool {
    if (rest.size() < sizeof(T)) return false;
    auto buffer = std::as_writable_bytes(std::span{&target, 1});
    ranges::copy(std::as_bytes(rest.first(sizeof(T))), buffer.begin());
    rest = rest.subspan(sizeof(T));
    return true;
  }

  auto block(Bytes& value) -> bool {
    int n{};
    if (!take(n) || n < 0 || std::cmp_greater(n, rest.size())) return false;
    value = rest.first(static_cast<std::size_t>(n));
    rest  = rest.subspan(static_cast<std::size_t>(n));
    return true;
  }
};

auto valid(int type, Bytes bytes, unsigned depth) -> bool {
  switch (type) {
  case E::type_boolean : return bytes.size() == 1 && static_cast<unsigned char>(bytes.front()) <= 1;
  case E::type_integer :
  case E::type_float   : return bytes.size() == 4;
  case E::type_double  : return bytes.size() == 8;
  case E::type_string_w: return bytes.size() % 2 == 0;
  case E::type_record  : break;
  case E::type_string_a:
  case E::type_unknown : return true;
  default              : return false;
  }
  if (depth >= limit::max_record_depth) return false;
  Reader input{bytes};
  int    count{};
  if (
    !input.take(count)
    || count < 0
    || std::cmp_greater(count, limit::max_record_items)
    || std::cmp_greater(count, input.rest.size() / 9)
  )
    return false;
  std::set<std::string_view> keys;
  for (int i = 0; i < count; ++i) {
    signed char tag{};
    Bytes       key, value;
    if (
      !input.take(tag)
      || !input.block(key)
      || !input.block(value)
      || !keys.emplace(key.data(), key.size()).second
      || !valid(tag, value, depth + 1)
    )
      return false;
  }
  return input.rest.empty();
}

auto read_file(io::Path const& path) -> result<std::vector<char>> {
  auto file = io::File::reader(path);
  if (!file) return std::unexpected(error::read_failed);
  auto length = file->size();
  if (!length || *length > bound) return std::unexpected(error::read_failed);
  std::vector<char> raw(static_cast<std::size_t>(*length));
  if (!file->read_exact(0, std::as_writable_bytes(std::span(raw))) || !file->close())
    return std::unexpected(error::read_failed);
  return raw;
}
}  // namespace

namespace {
constexpr auto invalid = std::unexpected(error::invalid_stream);
using Buffer           = std::vector<char>;

auto emit(Buffer& out, auto value) -> void { out.append_range(std::bit_cast<std::array<char, sizeof(value)>>(value)); }

using Kind = CommonValue::Kind;
}  // namespace

auto CommonCursor::consume(std::uint32_t children) noexcept -> bool {
  if (!depth_ || depth_ > depth_limit_ || (children && depth_ == depth_limit_)) return false;
  if (pending_ > budget_ || children > budget_ - pending_) return false;
  --budget_;
  pending_ = pending_ - 1 + children;
  --remaining_[depth_ - 1];
  if (children) remaining_[depth_++] = children;
  while (depth_ && !remaining_[depth_ - 1]) --depth_;
  return true;
}

template<class T>
auto CommonWriter::put(Kind tag, T value, std::uint32_t children) -> bool {
  if (out_.size() > limit::max_record_payload_bytes - 1 - sizeof(T) || !consume(children)) return false;
  emit(out_, tag);
  emit(out_, value);
  return true;
}

auto CommonWriter::write_integer(std::int64_t v) -> bool { return put(Kind::integer, v); }

auto CommonWriter::write_real(double v) -> bool { return put(Kind::real, v); }

auto CommonWriter::write_char(std::uint16_t v) -> bool { return put(Kind::character, v); }

auto CommonWriter::write_bool(bool v) -> bool { return put(Kind::boolean, v); }

auto CommonWriter::begin_array(std::uint32_t n) -> bool { return put(Kind::array, n, n); }

auto CommonReader::read_tag() const noexcept -> result<Kind> {
  if (complete() || !budget() || rest_.empty() || rest_.size() > limit::max_record_payload_bytes) return invalid;
  auto const tag = static_cast<Kind>(rest_.front());
  switch (tag) {
  case Kind::integer  :
  case Kind::real     :
  case Kind::character:
  case Kind::boolean  :
  case Kind::array    : return tag;
  default             : return invalid;
  }
}

template<class T>
auto CommonReader::take(Kind tag) -> result<T> {
  if (read_tag() != tag || rest_.size() < 1 + sizeof(T)) return invalid;
  Reader in{rest_.subspan(1)};
  T      v{};
  if (!in.take(v)) return invalid;
  std::uint32_t children{};
  if constexpr (std::same_as<T, std::uint32_t>) {
    if (v > in.rest.size() / 2) return invalid;
    children = v;
  }
  if constexpr (std::same_as<T, std::uint8_t>)
    if (v > 1) return invalid;
  if (!consume(children)) return invalid;
  rest_ = in.rest;
  return v;
}

auto CommonReader::char_sequence(std::uint32_t count) const noexcept -> bool {
  constexpr auto stride = 1 + sizeof(std::uint16_t);
  if (!count || count > rest_.size() / stride) return false;
  for (std::uint32_t i{}; i < count; ++i)
    if (static_cast<Kind>(rest_[i * stride]) != Kind::character) return false;
  return true;
}

auto CommonReader::read_integer() -> result<std::int64_t> { return take<std::int64_t>(Kind::integer); }

auto CommonReader::read_real() -> result<double> { return take<double>(Kind::real); }

auto CommonReader::read_char() -> result<std::uint16_t> { return take<std::uint16_t>(Kind::character); }

auto CommonReader::read_bool() -> result<bool> {
  auto v = take<std::uint8_t>(Kind::boolean);
  if (!v) return invalid;
  return *v != 0;
}

auto CommonReader::read_array_len() -> result<std::uint32_t> { return take<std::uint32_t>(Kind::array); }

namespace {
auto write_value(CommonWriter& out, CommonValue const& node) -> bool {
  switch (node.kind()) {
  case Kind::integer  : return out.write_integer(node.integer());
  case Kind::real     : return out.write_real(node.real());
  case Kind::character: return out.write_char(node.character());
  case Kind::boolean  : return out.write_bool(node.boolean());
  case Kind::array    : {
    auto const& list = node.array();
    if (list.size() > out.budget() || !out.begin_array(static_cast<std::uint32_t>(list.size()))) return false;
    for (auto const& v: list)
      if (!write_value(out, v)) return false;
    return true;
  }
  }
  return false;
}

// Validation (replay fields) walks the same stream without allocating a tree.
auto read_value(CommonReader& in, CommonValue* node) -> bool {
  auto tag = in.read_tag();
  if (!tag) return false;
  auto scalar = [&](auto v) {
    if (!v) return false;
    if (node) *node = CommonValue{*v};
    return true;
  };
  switch (*tag) {
  case Kind::integer  : return scalar(in.read_integer());
  case Kind::real     : return scalar(in.read_real());
  case Kind::character: return scalar(in.read_char());
  case Kind::boolean  : return scalar(in.read_bool());
  case Kind::array    : {
    auto n = in.read_array_len();
    if (!n) return false;
    std::vector<CommonValue> list;
    if (node) list.reserve(*n);
    for (std::uint32_t i{}; i < *n; ++i)
      if (!read_value(in, node ? &list.emplace_back() : nullptr)) return false;
    if (node) *node = CommonValue{std::move(list)};
    return true;
  }
  }
  return false;
}

auto inflate(Bytes src, Compression mode) -> result<Buffer> {
  std::unique_ptr<libdeflate_decompressor, decltype(&libdeflate_free_decompressor)> codec{
    libdeflate_alloc_decompressor(), &libdeflate_free_decompressor
  };
  if (!codec) return invalid;
  auto fn = mode == Compression::zlib ? libdeflate_zlib_decompress_ex : libdeflate_deflate_decompress_ex;
  for (std::size_t size = limit::initial_inflate_bytes; size <= limit::max_record_payload_bytes; size *= 2) {
    Buffer      out(size);
    std::size_t used{}, actual{};
    auto        status = fn(codec.get(), src.data(), src.size(), out.data(), size, &used, &actual);
    if (status == LIBDEFLATE_INSUFFICIENT_SPACE) continue;
    if (status != LIBDEFLATE_SUCCESS || used != src.size()) return invalid;
    out.resize(actual);
    return out;
  }
  return invalid;
}
}  // namespace

auto encode_common(CommonValue const& node) -> result<Buffer> {
  Buffer       out;
  CommonWriter writer{out};
  if (!write_value(writer, node) || !writer.finished()) return invalid;
  return out;
}

auto decode_common(Bytes src) -> result<CommonValue> {
  CommonReader in{src};
  CommonValue  node{};
  if (!read_value(in, &node) || !in.finished()) return invalid;
  return node;
}

auto valid_common(Bytes src) -> bool {
  CommonReader in{src};
  return read_value(in, nullptr) && in.finished();
}

auto common_payload(Bytes src, CommonEntryFormat format) -> result<Bytes> {
  if (src.size() > limit::max_record_payload_bytes) return invalid;
  if (format == CommonEntryFormat::ph3sx_plain) return src;
  Reader in{src};
  Bytes  payload;
  if (format != CommonEntryFormat::zlabel_sized || !in.block(payload) || !in.rest.empty()) return invalid;
  return payload;
}

auto encode_common_entry(std::optional<CommonValue> const& node, CommonEntryFormat format) -> result<Buffer> {
  Buffer out;
  if (format == CommonEntryFormat::zlabel_sized) out.resize(4);
  else if (format != CommonEntryFormat::ph3sx_plain) return invalid;
  CommonWriter writer{out};
  if (node && (!write_value(writer, *node) || !writer.finished())) return invalid;
  if (format == CommonEntryFormat::zlabel_sized) {
    auto const size = static_cast<std::uint32_t>(out.size() - 4);
    ranges::copy(std::bit_cast<std::array<char, 4>>(size), out.begin());
  }
  return out;
}

auto decode_common_entry(Bytes src, CommonEntryFormat format) -> result<std::optional<CommonValue>> {
  auto payload = common_payload(src, format);
  if (!payload) return invalid;
  if (payload->empty()) return std::nullopt;
  if (auto node = decode_common(*payload)) return std::move(*node);
  return invalid;
}

auto encode_untyped_entries(UntypedEntries const& entries) -> result<Buffer> {
  if (entries.size() > limit::max_record_items) return invalid;
  Buffer out;
  emit(out, static_cast<std::uint32_t>(entries.size()));
  std::set<std::string_view> keys;
  for (auto const& [key, data]: entries) {
    if (
      key.size() > limit::max_record_payload_bytes
      || data.size() > limit::max_record_payload_bytes
      || out.size() + key.size() + data.size() + 8 > limit::max_record_payload_bytes
      || !keys.insert(key).second
    )
      return invalid;
    emit(out, static_cast<std::uint32_t>(key.size()));
    out.append_range(key);
    emit(out, static_cast<std::uint32_t>(data.size()));
    out.append_range(data);
  }
  return out;
}

auto decode_untyped_entries(Bytes bytes) -> result<UntypedEntries> {
  Reader         input{bytes};
  UntypedEntries entries;
  std::uint32_t  count{};
  if (
    bytes.size() > limit::max_record_payload_bytes
    || !input.take(count)
    || count > limit::max_record_items
    || count > input.rest.size() / 8
  )
    return invalid;
  std::set<std::string_view> keys;
  for (std::uint32_t i = 0; i < count; ++i) {
    Bytes key, value;
    if (!input.block(key) || !input.block(value) || !keys.emplace(key.data(), key.size()).second) return invalid;
    entries.push_back({
      std::string(key.data(), key.size()), {value.begin(), value.end()}
    });
  }
  if (!input.rest.empty()) return invalid;
  return entries;
}

namespace {
constexpr std::string_view replay_magic{"DNHRPY\0\0", 8};
constexpr std::string_view common_magic{"DNHCDR\0\0", 8};
constexpr std::string_view config_magic{"DNHCNFG\0", 8};

auto accepts(std::string_view magic, Compression mode) -> bool {
  if (mode == Compression::automatic) return magic == config_magic || magic == common_magic || magic == replay_magic;
  if (mode == Compression::plain) return magic == config_magic || magic == common_magic;
  return (mode == Compression::deflate || mode == Compression::zlib)
      && (magic == replay_magic || magic == common_magic);
}

auto version_width(std::string_view magic, std::uint64_t version) -> unsigned {
  // ph3sx uses DATA_VERSION_* exactly. zlabel compares all but the last 24 bits.
  if (version == ph3sx_version) return 4;
  if ((version >> 24u) == (zlabel_version >> 24u)) return 8;
  // Legacy dnc configuration fixtures used version 1 at either width.
  if (magic == config_magic && version == 1) return 4;
  return 0;
}

auto zlib_header(Bytes bytes) -> bool {
  if (bytes.size() < 2) return false;
  auto const cmf   = static_cast<std::uint8_t>(bytes[0]);
  auto const flags = static_cast<std::uint8_t>(bytes[1]);
  return (cmf & 15u) == 8 && cmf <= 0x78 && (cmf * 256 + flags) % 31 == 0;
}
}  // namespace

auto encode_untyped_record(UntypedRecordFile const& file, std::string_view magic, Compression mode) -> result<Buffer> {
  if (!accepts(magic, mode)) return invalid;
  if (
    file.version_bytes != version_width(magic, file.version)
    && !(magic == config_magic && file.version == 1 && file.version_bytes == 8)
  )
    return invalid;
  // The decoder must reject a truncated 64-bit version field.
  if (magic == config_magic && file.version == 1 && file.version_bytes == 4 && file.entries.empty()) return invalid;
  Buffer out(magic.begin(), magic.end());
  if (file.version_bytes == 8) emit(out, file.version);
  else if (file.version_bytes == 4 && file.version <= std::numeric_limits<std::uint32_t>::max())
    emit(out, static_cast<std::uint32_t>(file.version));
  else return invalid;
  auto src = encode_untyped_entries(file.entries);
  if (!src) return invalid;
  if (mode == Compression::automatic) mode = magic == replay_magic ? Compression::zlib : Compression::plain;
  if (mode == Compression::plain) out.append_range(*src);
  else {
    std::unique_ptr<libdeflate_compressor, decltype(&libdeflate_free_compressor)> codec{
      libdeflate_alloc_compressor(6), &libdeflate_free_compressor
    };
    if (!codec) return invalid;
    Buffer compressed(libdeflate_zlib_compress_bound(codec.get(), src->size()));
    auto   n = libdeflate_zlib_compress(codec.get(), src->data(), src->size(), compressed.data(), compressed.size());
    if (n < 6) return invalid;
    auto block = Bytes(compressed).first(n);
    out.append_range(mode == Compression::deflate ? block.subspan(2, n - 6) : block);
  }
  return out;
}

auto decode_untyped_record(Bytes bytes, std::string_view magic, Compression mode) -> result<UntypedRecordFile> {
  if (!accepts(magic, mode) || bytes.size() < 16 || !ranges::equal(bytes.first(8), magic)) return invalid;
  Reader        header_bytes{bytes.subspan(8)};
  std::uint64_t version{};
  if (!header_bytes.take(version)) return invalid;
  auto width = version_width(magic, version);
  if (width != 8) {
    auto const low = static_cast<std::uint32_t>(version);
    width          = version_width(magic, low);
    if (width != 4) return invalid;
    // An empty short config is indistinguishable from a truncated legacy wide header.
    if (magic == config_magic && version == 1) width = 8;
    version = low;
  }
  auto src = bytes.subspan(8 + width);
  if (mode == Compression::automatic) {
    if (magic == config_magic) mode = Compression::plain;
    else {
      // Native DNHCDR records are plain. Their bounded count and complete
      // entry layout distinguish them from compressed compatibility files.
      if (magic == common_magic) {
        if (auto entries = decode_untyped_entries(src)) return UntypedRecordFile{version, std::move(*entries), width};
      }
      mode = zlib_header(src) ? Compression::zlib : Compression::deflate;
    }
  }
  Buffer storage;
  if (mode != Compression::plain) {
    auto decoded = inflate(src, mode);
    if (!decoded) return invalid;
    storage = std::move(*decoded);
    src     = storage;
  }
  auto entries = decode_untyped_entries(src);
  if (!entries) return invalid;
  return UntypedRecordFile{version, std::move(*entries), width};
}

auto read_untyped_record(std::string_view path, FileHeader expected) -> result<UntypedRecordFile> {
  auto bytes = read_file(io::resolved(io::native_path(path)));
  if (!bytes) return std::unexpected(error::read_failed);
  return decode_untyped_record(*bytes, expected.magic);
}

auto ByteBuffer::operator=(ByteBuffer&& other) noexcept -> ByteBuffer& {
  if (this != &other) {
    owned_  = std::move(other.owned_);
    local_  = std::exchange(other.local_, {});
    size_   = std::exchange(other.size_, 0);
    cursor_ = std::exchange(other.cursor_, 0);
  }
  return *this;
}

auto ByteBuffer::copy_from(ByteBuffer const& other) -> void {
  if (this == &other) return;
  owned_.assign_range(other.bytes());
  size_   = other.size_;
  cursor_ = other.cursor_;
}

auto ByteBuffer::clear_contents() noexcept -> void {
  owned_.clear();
  cursor_ = size_ = 0;
}

auto ByteBuffer::attach_buffer(char* buffer, int count) noexcept -> void {
  clear_contents();
  local_ = buffer && count > 0 ? std::span(buffer, static_cast<std::size_t>(count)) : std::span<char>{};
}

auto ByteBuffer::seek_position(int offset) noexcept -> void {
  cursor_ = static_cast<std::size_t>(ranges::clamp(offset, 0, get_size()));
}

auto ByteBuffer::set_size(int size) -> bool {
  if (size < 0) return false;
  auto n = static_cast<std::size_t>(size);
  if (n <= local_.size()) {
    if (!owned_.empty() && n)
      ranges::copy_n(owned_.begin(), static_cast<std::ptrdiff_t>(ranges::min(size_, n)), local_.begin());
    owned_.clear();
    if (n > size_) ranges::fill(local_.subspan(size_, n - size_), char{});
  } else {
    if (owned_.empty() && size_) owned_.assign_range(local_.first(size_));
    owned_.resize(n);
  }
  size_   = n;
  cursor_ = ranges::min(cursor_, n);
  return true;
}

auto ByteBuffer::get_pointer(int offset) noexcept -> char* {
  if (offset < 0 || offset > get_size()) return nullptr;
  return (size_ == 0 ? &empty_ : owned_.empty() ? local_.data() : owned_.data()) + offset;
}

auto ByteBuffer::bytes() const noexcept -> Bytes {
  return {size_ == 0 ? &empty_ : owned_.empty() ? local_.data() : owned_.data(), size_};
}

auto ByteBuffer::write_buffer_bytes(void const* data, std::size_t length) -> std::size_t {
  if (!length || !data || length > bound - cursor_) return 0;
  auto end      = cursor_ + length;
  auto first    = reinterpret_cast<std::uintptr_t>(get_pointer());
  auto source   = reinterpret_cast<std::uintptr_t>(data);
  bool internal = source >= first && source - first < size_;
  if (internal && length > size_ - (source - first)) return 0;
  if (end > size_ && !set_size(static_cast<int>(end))) return 0;
  if (internal) data = get_pointer() + (source - first);
  std::memmove(get_pointer() + cursor_, data, length);
  cursor_ = end;
  return length;
}

auto ByteBuffer::read_into(void* data, std::size_t length) noexcept -> std::size_t {
  if (!data) return 0;
  auto n = ranges::min(length, size_ - cursor_);
  if (n) std::memmove(data, get_pointer() + cursor_, n);
  cursor_ += n;
  return n;
}

auto RecordBuffer::get_key_list() const -> std::vector<std::string> {
  return entries_ | views::keys | ranges::to<std::vector>();
}

auto RecordBuffer::get_entry(std::string_view key) -> RecordEntry* {
  auto it = entries_.find(key);
  return it == entries_.end() ? nullptr : &it->second;
}

auto RecordBuffer::get_entry(std::string_view key) const -> RecordEntry const* {
  auto it = entries_.find(key);
  return it == entries_.end() ? nullptr : &it->second;
}

auto RecordBuffer::get_entry_type(std::string_view key) const -> int {
  auto* e = get_entry(key);
  return e ? e->type : E::type_noentry;
}

auto RecordBuffer::get_entry_size(std::string_view key) const -> int {
  auto* e = get_entry(key);
  return e ? e->buffer.get_size() : 0;
}

auto RecordBuffer::get_record(std::string_view key, void* output, std::size_t size) const -> bool {
  auto* e = get_entry(key);
  if (!e || size > e->buffer.bytes().size() || (size && !output)) return false;
  if (e->type == E::type_boolean && size && static_cast<unsigned char>(e->buffer.bytes().front()) > 1) return false;
  if (size) std::memmove(output, e->buffer.bytes().data(), size);
  return true;
}

auto RecordBuffer::set_record(int type, std::string key, void const* data, std::size_t size) -> bool {
  if (size > bound || key.size() > bound || (!data && size)) return false;
  RecordEntry e{type, {}};
  if (size && e.buffer.write_buffer_bytes(data, size) != size) return false;
  entries_.insert_or_assign(std::move(key), std::move(e));
  return true;
}

namespace {
auto wide_payload(RecordEntry const& entry) -> std::wstring {
  return text::read_utf16(std::as_bytes(entry.buffer.bytes()));
}
}  // namespace

auto RecordBuffer::get_record_as_string_a(std::string_view key) const -> std::string {
  auto const* entry = get_entry(key);
  if (!entry) return {};
  if (entry->type == E::type_string_w)
    return text::to_codepage(
      wide_payload(*entry), text::script_codepage() == text::CodepagePreference::cp936 ? 936u : 932u
    );
  if (entry->type == E::type_string_a) return std::string(std::from_range, entry->buffer.bytes());
  return {};
}

auto RecordBuffer::get_record_as_string(std::string_view key) const -> std::string {
  auto const* entry = get_entry(key);
  if (!entry) return {};
  if (entry->type == E::type_string_w) return text::to_utf8(wide_payload(*entry)).value_or("");
  if (entry->type != E::type_string_a) return {};
  auto bytes = entry->buffer.bytes();
  return text::to_utf8(
           text::from_codepage(
             std::string_view{bytes.begin(), bytes.end()},
             text::script_codepage() == text::CodepagePreference::cp936 ? 936u : 932u
           )
  )
    .value_or("");
}

auto RecordBuffer::set_record_as_string(std::string key, std::string_view value) -> bool {
  auto wide = text::from_utf8(value);
  if (!wide) return false;
  if constexpr (sizeof(wchar_t) == 2)
    return set_record(E::type_string_w, std::move(key), wide->data(), wide->size() * 2);
  auto units = text::utf16_units(*wide);
  return set_record(E::type_string_w, std::move(key), units.data(), units.size() * 2);
}

auto RecordBuffer::set_record_as_record_buffer(std::string key, RecordBuffer const& value) -> bool {
  auto raw = value.encode();
  return raw && set_record(E::type_record, std::move(key), raw->data(), raw->size());
}

auto RecordBuffer::get_record_as_record_buffer(std::string_view key, RecordBuffer& value) const -> bool {
  auto* e = get_entry(key);
  return e && e->type == E::type_record && value.decode(e->buffer.bytes());
}

auto RecordBuffer::encode(std::string_view prefix) const -> result<std::vector<char>> {
  if (prefix.size() > bound - 4 || entries_.size() > limit::max_record_items) return invalid;
  std::vector<char> raw(std::from_range, prefix);
  auto              integer = [&](int n) { raw.append_range(std::bit_cast<std::array<char, 4>>(n)); };
  integer(get_entry_count());
  for (auto const& [key, e]: entries_) {
    auto bytes = e.buffer.bytes();
    if (9 + key.size() + bytes.size() > bound - raw.size() || !valid(e.type, bytes, 1)) return invalid;
    raw.push_back(static_cast<char>(e.type));
    integer(static_cast<int>(key.size()));
    raw.append_range(key);
    integer(e.buffer.get_size());
    raw.append_range(bytes);
  }
  return raw;
}

auto RecordBuffer::decode(Bytes bytes, std::string_view prefix) -> bool {
  if (bytes.size() > bound || !ranges::starts_with(bytes, prefix)) return false;
  Reader input{bytes.subspan(prefix.size())};
  int    count{};
  if (
    !input.take(count)
    || count < 0
    || std::cmp_greater(count, limit::max_record_items)
    || std::cmp_greater(count, input.rest.size() / 9)
  )
    return false;
  RecordBuffer next;
  for (int i = 0; i < count; ++i) {
    signed char type{};
    Bytes       name, data;
    if (!input.take(type) || !input.block(name) || !input.block(data) || !valid(type, data, 1)) return false;
    std::string key(std::from_range, name);
    if (next.is_exists(key) || !next.set_record(type, std::move(key), data.data(), data.size())) return false;
  }
  if (!input.rest.empty()) return false;
  entries_.swap(next.entries_);
  return true;
}

auto RecordBuffer::read_from_file(std::string_view path, FileHeader expected) -> bool {
  auto bytes = read_file(io::resolved(io::native_path(path)));
  if (bytes && decode(*bytes, expected.magic)) return true;
  clear_contents();
  return false;
}

auto RecordBuffer::write_to_file(std::string_view path, FileHeader expected, bool durable, Verify verify) const
  -> bool {
  auto bytes = encode(expected.magic);
  if (!bytes) return false;
  auto check = [&](io::Path const& temp) {
    auto         actual = read_file(temp);
    RecordBuffer restored;
    return actual && *actual == *bytes && restored.decode(*actual, expected.magic) && verify(restored);
  };
  return io::atomic_write(
           io::native_path(path),
           std::as_bytes(std::span(*bytes)),
           durable,
           {},
           engine::FunctionRef<bool(io::Path const&)>(check)
  )
    .has_value();
}
}  // namespace engine::record
