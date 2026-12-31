export module dnc.engine.core.record;
import std;
import dnc.engine.core.callback;
import dnc.engine.core.type;

namespace ranges = std::ranges;

export namespace engine::record {
inline constexpr std::string_view header = "RecordBufferFile";
using Bytes                              = std::span<char const>;

class WriteQueue {
  struct Impl;
  std::unique_ptr<Impl> impl_;

 public:
  WriteQueue();
  ~WriteQueue();
  [[nodiscard]] auto submit(std::string_view path, Bytes data, bool durable) -> bool;
  auto               wait(std::string_view path) -> void;
  auto               drain() -> void;
  [[nodiscard]] auto writes() const noexcept -> std::size_t;
};

struct UntypedRecordEntry {
  std::string       key;
  std::vector<char> data;
};

using UntypedEntries = std::vector<UntypedRecordEntry>;
enum class Compression : std::uint8_t { automatic, plain, zlib, deflate };

struct CommonValue {
  // The tag values are shared by DNHCDR and DNHRPY.
  enum class Kind : std::uint8_t { integer = 1, real = 2, character = 4, boolean = 8, array = 16 };

  CommonValue() noexcept = default;

  explicit CommonValue(std::int64_t v) noexcept: kind_{Kind::integer}, payload_{pack(v)} {}

  explicit CommonValue(double v) noexcept: kind_{Kind::real}, payload_{pack(v)} {}

  explicit CommonValue(std::uint16_t v) noexcept: kind_{Kind::character}, payload_{pack(v)} {}

  explicit CommonValue(bool v) noexcept: kind_{Kind::boolean}, payload_{pack(static_cast<std::uint8_t>(v ? 1u : 0u))} {}

  explicit CommonValue(std::vector<CommonValue> v) noexcept: kind_{Kind::array}, array_{std::move(v)} {}

  CommonValue(CommonValue const&)     = default;
  CommonValue(CommonValue&&) noexcept = default;

  // Pass by value so assigning from a child inside array_ never aliases this->array_.
  auto operator=(CommonValue other) noexcept -> CommonValue& {
    kind_    = other.kind_;
    payload_ = other.payload_;
    array_   = std::move(other.array_);
    return *this;
  }

  ~CommonValue() = default;

  [[nodiscard]] auto kind() const noexcept -> Kind { return kind_; }

  [[nodiscard]] auto integer() const noexcept -> std::int64_t { return unpack<std::int64_t>(payload_); }

  [[nodiscard]] auto real() const noexcept -> double { return unpack<double>(payload_); }

  [[nodiscard]] auto character() const noexcept -> std::uint16_t { return unpack<std::uint16_t>(payload_); }

  [[nodiscard]] auto boolean() const noexcept -> bool { return std::to_integer<std::uint8_t>(payload_[0]) != 0; }

  [[nodiscard]] auto array() const noexcept -> std::vector<CommonValue> const& { return array_; }

 private:
  using Payload = std::array<std::byte, 8>;

  template<class T>
  static constexpr auto pack(T v) noexcept -> Payload {
    Payload out{};
    ranges::copy(std::bit_cast<std::array<std::byte, sizeof(T)>>(v), out.begin());
    return out;
  }

  template<class T>
  static constexpr auto unpack(Payload const& storage) noexcept -> T {
    std::array<std::byte, sizeof(T)> raw{};
    ranges::copy(std::span{storage}.first<sizeof(T)>(), raw.begin());
    return std::bit_cast<T>(raw);
  }

  Kind                     kind_{Kind::integer};
  Payload                  payload_{};
  std::vector<CommonValue> array_{};
};

[[nodiscard]] auto encode_common(CommonValue const&) -> result<std::vector<char>>;
[[nodiscard]] auto decode_common(Bytes) -> result<CommonValue>;
enum class CommonEntryFormat : std::uint8_t { ph3sx_plain, zlabel_sized };
inline constexpr std::uint32_t ph3sx_version  = 0x026d0005u;
inline constexpr std::uint64_t zlabel_version = 0x26d0010004000000ULL;

// Each level counts children still due. The first level expects exactly one root.
class CommonCursor {
  std::array<std::uint32_t, limit::max_record_depth> remaining_{1};
  std::uint32_t                                      depth_{1}, depth_limit_, budget_, pending_{1};

 protected:
  explicit CommonCursor(std::uint32_t depth_limit, std::uint32_t budget) noexcept:
    depth_limit_{ranges::min(depth_limit, limit::max_record_depth)},
    budget_{ranges::min(budget, limit::max_record_items)} {}

  [[nodiscard]] auto consume(std::uint32_t children) noexcept -> bool;

  [[nodiscard]] auto complete() const noexcept -> bool { return depth_ == 0; }

 public:
  [[nodiscard]] auto budget() const noexcept -> std::uint32_t { return budget_; }
};

class CommonWriter: public CommonCursor {
  std::vector<char>& out_;
  template<class T>
  auto put(CommonValue::Kind tag, T value, std::uint32_t children = 0) -> bool;

 public:
  explicit CommonWriter(
    std::vector<char>& out,
    std::uint32_t      depth_limit = limit::max_record_depth,
    std::uint32_t      budget      = limit::max_record_items
  ) noexcept:
    CommonCursor{depth_limit, budget}, out_{out} {}

  [[nodiscard]] auto write_integer(std::int64_t) -> bool;
  [[nodiscard]] auto write_real(double) -> bool;
  [[nodiscard]] auto write_char(std::uint16_t) -> bool;
  [[nodiscard]] auto write_bool(bool) -> bool;
  [[nodiscard]] auto begin_array(std::uint32_t) -> bool;

  [[nodiscard]] auto finished() const noexcept -> bool { return complete(); }
};

class CommonReader: public CommonCursor {
  Bytes rest_;
  template<class T>
  auto take(CommonValue::Kind tag) -> result<T>;

 public:
  explicit CommonReader(
    Bytes         src,
    std::uint32_t depth_limit = limit::max_record_depth,
    std::uint32_t budget      = limit::max_record_items
  ) noexcept:
    CommonCursor{depth_limit, budget}, rest_{src} {}

  // Peek without consuming. The typed read commits both the tag and its payload.
  [[nodiscard]] auto read_tag() const noexcept -> result<CommonValue::Kind>;
  [[nodiscard]] auto char_sequence(std::uint32_t count) const noexcept -> bool;
  [[nodiscard]] auto read_integer() -> result<std::int64_t>;
  [[nodiscard]] auto read_real() -> result<double>;
  [[nodiscard]] auto read_char() -> result<std::uint16_t>;
  [[nodiscard]] auto read_bool() -> result<bool>;
  [[nodiscard]] auto read_array_len() -> result<std::uint32_t>;

  [[nodiscard]] auto finished() const noexcept -> bool { return complete() && rest_.empty(); }
};

[[nodiscard]] auto common_payload(Bytes, CommonEntryFormat) -> result<Bytes>;
[[nodiscard]] auto valid_common(Bytes) -> bool;
[[nodiscard]] auto encode_common_entry(std::optional<CommonValue> const&, CommonEntryFormat)
  -> result<std::vector<char>>;
[[nodiscard]] auto decode_common_entry(Bytes, CommonEntryFormat) -> result<std::optional<CommonValue>>;
[[nodiscard]] auto encode_untyped_entries(UntypedEntries const&) -> result<std::vector<char>>;
[[nodiscard]] auto decode_untyped_entries(Bytes) -> result<UntypedEntries>;

struct FileHeader {
  std::string_view magic{header};
};

struct UntypedRecordFile {
  std::uint64_t  version{};
  UntypedEntries entries;
  unsigned       version_bytes{8};
};

[[nodiscard]] auto
encode_untyped_record(UntypedRecordFile const&, std::string_view magic, Compression = Compression::automatic)
  -> result<std::vector<char>>;
[[nodiscard]] auto
decode_untyped_record(Bytes bytes, std::string_view expected_magic, Compression = Compression::automatic)
  -> result<UntypedRecordFile>;
[[nodiscard]] auto read_untyped_record(std::string_view path, FileHeader expected) -> result<UntypedRecordFile>;

class ByteBuffer {
  std::vector<char> owned_;
  std::span<char>   local_;
  std::size_t       size_{}, cursor_{};
  char              empty_{};

 public:
  ByteBuffer() = default;

  ByteBuffer(ByteBuffer const& other) { copy_from(other); }

  auto operator=(ByteBuffer const& other) -> ByteBuffer& {
    copy_from(other);
    return *this;
  }

  ByteBuffer(ByteBuffer&& other) noexcept:
    owned_(std::move(other.owned_)),
    local_(std::exchange(other.local_, {})),
    size_(std::exchange(other.size_, 0)),
    cursor_(std::exchange(other.cursor_, 0)) {}

  auto operator=(ByteBuffer&& other) noexcept -> ByteBuffer&;
  ~ByteBuffer() = default;
  auto copy_from(ByteBuffer const& other) -> void;
  auto clear_contents() noexcept -> void;
  auto attach_buffer(char* buffer, int count) noexcept -> void;
  auto seek_position(int offset) noexcept -> void;
  auto set_size(int size) -> bool;

  [[nodiscard]] auto get_offset() const noexcept -> int { return static_cast<int>(cursor_); }

  [[nodiscard]] auto get_size() const noexcept -> int { return static_cast<int>(size_); }

  [[nodiscard]] auto get_pointer(int offset = 0) noexcept -> char*;
  [[nodiscard]] auto bytes() const noexcept -> Bytes;
  auto               write_buffer_bytes(void const* data, std::size_t length) -> std::size_t;
  auto               read_into(void* data, std::size_t length) noexcept -> std::size_t;

  auto write_integer(int value) -> bool { return write_buffer_bytes(&value, sizeof(value)) == sizeof(value); }

  [[nodiscard]] auto read_integer() noexcept -> int {
    int value{};
    return read_into(&value, sizeof(value)) == sizeof(value) ? value : 0;
  }
};

struct Window {
  int length{}, base{};
};

class FileCursor {
  int offset_{};

 public:
  auto reset() noexcept -> void { offset_ = 0; }

  [[nodiscard]] auto position() const noexcept -> int { return offset_; }

  [[nodiscard]] auto seek(int offset, Window bounds, engine::FunctionRef<bool(int)> apply) -> bool {
    if (
      offset < 0
      || offset > bounds.length
      || bounds.base < 0
      || bounds.base > std::numeric_limits<int>::max() - offset
      || !apply(bounds.base + offset)
    )
      return false;
    offset_ = offset;
    return true;
  }

  [[nodiscard]] auto read(std::span<char> output, int length, engine::FunctionRef<std::size_t(std::span<char>)> fetch)
    -> std::size_t {
    if (offset_ >= length) return 0;
    auto part = output.first(ranges::min(output.size(), static_cast<std::size_t>(length - offset_)));
    auto n    = fetch(part);
    if (n > part.size()) return 0;
    offset_ += static_cast<int>(n);
    return n;
  }
};

struct RecordEntry {
  enum : std::int8_t {
    type_noentry = -2,
    type_unknown = -1,
    type_boolean = 1,
    type_integer,
    type_float,
    type_double,
    type_string_a,
    type_record,
    type_string_w
  };

  // The script and stage readers still refer to these two legacy names.
  static constexpr auto TYPE_UNKNOWN = type_unknown;
  static constexpr auto TYPE_INTEGER = type_integer;

  int        type{type_unknown};
  ByteBuffer buffer;

  [[nodiscard]] auto get_buffer_ref() noexcept -> ByteBuffer& { return buffer; }
};

class RecordBuffer {
  std::map<std::string, RecordEntry, std::less<>> entries_;

 public:
  auto clear_contents() -> void { entries_.clear(); }

  auto erase(std::string_view key) -> void {
    if (auto it = entries_.find(key); it != entries_.end()) entries_.erase(it);
  }

  [[nodiscard]] auto get_entry_count() const noexcept -> int { return static_cast<int>(entries_.size()); }

  [[nodiscard]] auto is_exists(std::string_view key) const -> bool { return entries_.contains(key); }

  [[nodiscard]] auto get_key_list() const -> std::vector<std::string>;
  [[nodiscard]] auto get_entry(std::string_view key) -> RecordEntry*;
  [[nodiscard]] auto get_entry(std::string_view key) const -> RecordEntry const*;
  [[nodiscard]] auto get_entry_type(std::string_view key) const -> int;
  [[nodiscard]] auto get_entry_size(std::string_view key) const -> int;
  [[nodiscard]] auto get_record(std::string_view key, void* output, std::size_t size) const -> bool;

  template<class T>
  requires std::is_trivially_copyable_v<T> [[nodiscard]] auto get_record(std::string_view key, T& value) const -> bool {
    return get_record(key, &value, sizeof(value));
  }

  auto set_record(int type, std::string key, void const* data, std::size_t size) -> bool;

  auto set_record(std::string key, void const* data, std::size_t size) -> bool {
    return set_record(RecordEntry::type_unknown, std::move(key), data, size);
  }

  [[nodiscard]] auto get_record_as_string_a(std::string_view key) const -> std::string;
  [[nodiscard]] auto get_record_as_string(std::string_view key) const -> std::string;

  auto set_record_as_string_a(std::string key, std::string_view text) -> bool {
    return set_record(RecordEntry::type_string_a, std::move(key), text.data(), text.size());
  }

  auto set_record_as_string(std::string key, std::string_view value) -> bool;

  auto               set_record_as_record_buffer(std::string key, RecordBuffer const& value) -> bool;
  [[nodiscard]] auto get_record_as_record_buffer(std::string_view key, RecordBuffer& value) const -> bool;

  auto set_record_as_boolean(std::string key, bool value) -> bool {
    return set_record(RecordEntry::type_boolean, std::move(key), &value, sizeof(value));
  }

  [[nodiscard]] auto get_record_as_boolean(std::string_view key) const -> bool {
    unsigned char value{};
    auto const    type = get_entry_type(key);
    return (type == RecordEntry::type_boolean || type == RecordEntry::type_unknown)
        && get_entry_size(key) == sizeof(value)
        && get_record(key, value)
        && value == 1;
  }

  auto set_record_as_integer(std::string key, int value) -> bool {
    return set_record(RecordEntry::type_integer, std::move(key), &value, sizeof(value));
  }

  [[nodiscard]] auto get_record_as_integer(std::string_view key) const -> int {
    int        value{};
    auto const type = get_entry_type(key);
    return (type == RecordEntry::type_integer || type == RecordEntry::type_unknown)
            && get_entry_size(key) == sizeof(value)
            && get_record(key, value)
           ? value
           : int{};
  }

  auto set_record_as_float(std::string key, float value) -> bool {
    return set_record(RecordEntry::type_float, std::move(key), &value, sizeof(value));
  }

  [[nodiscard]] auto get_record_as_float(std::string_view key) const -> float {
    float      value{};
    auto const type = get_entry_type(key);
    return (type == RecordEntry::type_float || type == RecordEntry::type_unknown)
            && get_entry_size(key) == sizeof(value)
            && get_record(key, value)
           ? value
           : float{};
  }

  auto set_record_as_double(std::string key, double value) -> bool {
    return set_record(RecordEntry::type_double, std::move(key), &value, sizeof(value));
  }

  [[nodiscard]] auto get_record_as_double(std::string_view key) const -> double {
    double     value{};
    auto const type = get_entry_type(key);
    return (type == RecordEntry::type_double || type == RecordEntry::type_unknown)
            && get_entry_size(key) == sizeof(value)
            && get_record(key, value)
           ? value
           : double{};
  }

  [[nodiscard]] auto encode(std::string_view prefix = {}) const -> result<std::vector<char>>;
  [[nodiscard]] auto decode(Bytes bytes, std::string_view prefix = {}) -> bool;
  [[nodiscard]] auto read_from_file(std::string_view path, FileHeader expected = {}) -> bool;
  using Verify = engine::FunctionRef<bool(RecordBuffer const&)>;

  static auto accept_record(RecordBuffer const&) noexcept -> bool { return true; }

  [[nodiscard]] auto write_to_file(
    std::string_view path,
    FileHeader       expected = {},
    bool             durable  = true,
    Verify           verify   = accept_record
  ) const -> bool;
};
}  // namespace engine::record
