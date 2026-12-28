export module dnc.engine.core.record;
import std;
import dnc.engine.core.type;

export namespace engine::record {
inline constexpr std::string_view header = "RecordBufferFile";
using Bytes                              = std::span<char const>;

struct UntypedRecordEntry {
  std::string       key;
  std::vector<char> data;
};

using UntypedEntries = std::vector<UntypedRecordEntry>;
enum class Compression { automatic, plain, zlib, deflate };
struct CommonValue {
  std::variant<std::int64_t, double, std::uint16_t, bool, std::vector<CommonValue>> value;
};
[[nodiscard]] auto encode_common(CommonValue const&) -> result<std::vector<char>>;
[[nodiscard]] auto decode_common(Bytes) -> result<CommonValue>;
// DNHCDR and DNHRPY use the same length-prefixed ScriptCommonData fields.
[[nodiscard]] auto encode_common_entry(std::optional<CommonValue> const&) -> result<std::vector<char>>;
[[nodiscard]] auto decode_common_entry(Bytes) -> result<std::optional<CommonValue>>;
[[nodiscard]] auto encode_untyped_entries(UntypedEntries const&) -> result<std::vector<char>>;
[[nodiscard]] auto decode_untyped_entries(Bytes) -> result<UntypedEntries>;

struct UntypedRecordFile {
  std::uint64_t                  version{};
  UntypedEntries entries;
  unsigned version_bytes{8};
};

[[nodiscard]] auto encode_untyped_record(UntypedRecordFile const&, std::string_view magic,
                                         Compression = Compression::automatic) -> result<std::vector<char>>;
[[nodiscard]] auto decode_untyped_record(Bytes bytes, std::string_view expected_magic,
                                         Compression = Compression::automatic)
  -> result<UntypedRecordFile>;
[[nodiscard]] auto read_untyped_record(std::string_view path, std::string_view expected_magic)
  -> result<UntypedRecordFile>;

class ByteBuffer {
  std::vector<char> owned_;
  std::span<char>   local_;
  std::size_t       size_{}, cursor_{};
  char              empty_{};

 public:
  ByteBuffer() = default;

  ByteBuffer(ByteBuffer const& other) { copy_from(other); }

  ByteBuffer& operator=(ByteBuffer const& other) {
    copy_from(other);
    return *this;
  }

  ByteBuffer(ByteBuffer&& other) noexcept:
    owned_(std::move(other.owned_)),
    local_(std::exchange(other.local_, {})),
    size_(std::exchange(other.size_, 0)),
    cursor_(std::exchange(other.cursor_, 0)) {}

  ByteBuffer& operator=(ByteBuffer&& other) noexcept;
  ~ByteBuffer() = default;
  void copy_from(ByteBuffer const& other);
  void clear_contents() noexcept;
  void attach_buffer(char* buffer, int count) noexcept;
  void seek_position(int offset) noexcept;
  bool set_size(int size);

  [[nodiscard]] int get_offset() const noexcept { return static_cast<int>(cursor_); }

  [[nodiscard]] int get_size() const noexcept { return static_cast<int>(size_); }

  [[nodiscard]] char* get_pointer(int offset = 0) noexcept;
  [[nodiscard]] Bytes bytes() const noexcept;
  std::size_t         write_buffer_bytes(void const* data, std::size_t length);
  std::size_t         read_into(void* data, std::size_t length) noexcept;

  bool write_integer(int value) { return write_buffer_bytes(&value, sizeof(value)) == sizeof(value); }

  [[nodiscard]] int read_integer() noexcept {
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
  void reset() noexcept { offset_ = 0; }

  [[nodiscard]] int position() const noexcept { return offset_; }

  [[nodiscard]] bool seek(int offset, Window bounds, std::function_ref<bool(int)> apply) {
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

  [[nodiscard]] std::size_t
  read(std::span<char> output, int length, std::function_ref<std::size_t(std::span<char>)> fetch) {
    if (offset_ >= length) return 0;
    auto part = output.first(std::min(output.size(), static_cast<std::size_t>(length - offset_)));
    auto n    = fetch(part);
    if (n > part.size()) return 0;
    offset_ += static_cast<int>(n);
    return n;
  }
};

struct RecordEntry {
  enum : std::int8_t {
    TYPE_NOENTRY = -2,
    TYPE_UNKNOWN = -1,
    TYPE_BOOLEAN = 1,
    TYPE_INTEGER,
    TYPE_FLOAT,
    TYPE_DOUBLE,
    TYPE_STRING_A,
    TYPE_RECORD,
    TYPE_STRING_W
  };

  int        type{TYPE_UNKNOWN};
  ByteBuffer buffer;

  [[nodiscard]] ByteBuffer& get_buffer_ref() noexcept { return buffer; }
};

class RecordBuffer {
  std::map<std::string, RecordEntry, std::less<>> entries_;

 public:
  void clear_contents() { entries_.clear(); }

  void erase(std::string_view key) { entries_.erase(key); }

  [[nodiscard]] int get_entry_count() const noexcept { return static_cast<int>(entries_.size()); }

  [[nodiscard]] bool is_exists(std::string_view key) const { return entries_.contains(key); }

  [[nodiscard]] auto               get_key_list() const -> std::vector<std::string>;
  [[nodiscard]] RecordEntry*       get_entry(std::string_view key);
  [[nodiscard]] RecordEntry const* get_entry(std::string_view key) const;
  [[nodiscard]] int                get_entry_type(std::string_view key) const;
  [[nodiscard]] int                get_entry_size(std::string_view key) const;
  [[nodiscard]] bool               get_record(std::string_view key, void* output, std::size_t size) const;

  template<class T>
  requires std::is_trivially_copyable_v<T> [[nodiscard]] bool get_record(std::string_view key, T& value) const {
    return get_record(key, &value, sizeof(value));
  }

  bool set_record(int type, std::string key, void const* data, std::size_t size);

  bool set_record(std::string key, void const* data, std::size_t size) {
    return set_record(RecordEntry::TYPE_UNKNOWN, std::move(key), data, size);
  }

  [[nodiscard]] std::string  get_record_as_string_a(std::string_view key) const;
  [[nodiscard]] std::string get_record_as_string(std::string_view key) const;

  bool set_record_as_string_a(std::string key, std::string_view text) {
    return set_record(RecordEntry::TYPE_STRING_A, std::move(key), text.data(), text.size());
  }

  bool set_record_as_string(std::string key, std::string_view value);

  bool               set_record_as_record_buffer(std::string key, RecordBuffer const& value);
  [[nodiscard]] bool get_record_as_record_buffer(std::string_view key, RecordBuffer& value) const;

  bool set_record_as_boolean(std::string key, bool value) {
    return set_record(RecordEntry::TYPE_BOOLEAN, std::move(key), &value, sizeof(value));
  }

  [[nodiscard]] bool get_record_as_boolean(std::string_view key) const {
    unsigned char value{};
    auto const    type = get_entry_type(key);
    return (type == RecordEntry::TYPE_BOOLEAN || type == RecordEntry::TYPE_UNKNOWN)
        && get_entry_size(key) == sizeof(value)
        && get_record(key, value)
        && value == 1;
  }

  bool set_record_as_integer(std::string key, int value) {
    return set_record(RecordEntry::TYPE_INTEGER, std::move(key), &value, sizeof(value));
  }

  [[nodiscard]] int get_record_as_integer(std::string_view key) const {
    int value{};
    auto const type = get_entry_type(key);
    return (type == RecordEntry::TYPE_INTEGER || type == RecordEntry::TYPE_UNKNOWN)
            && get_entry_size(key) == sizeof(value)
            && get_record(key, value)
           ? value
           : int{};
  }

  bool set_record_as_float(std::string key, float value) {
    return set_record(RecordEntry::TYPE_FLOAT, std::move(key), &value, sizeof(value));
  }

  [[nodiscard]] float get_record_as_float(std::string_view key) const {
    float value{};
    auto const type = get_entry_type(key);
    return (type == RecordEntry::TYPE_FLOAT || type == RecordEntry::TYPE_UNKNOWN)
            && get_entry_size(key) == sizeof(value)
            && get_record(key, value)
           ? value
           : float{};
  }

  bool set_record_as_double(std::string key, double value) {
    return set_record(RecordEntry::TYPE_DOUBLE, std::move(key), &value, sizeof(value));
  }

  [[nodiscard]] double get_record_as_double(std::string_view key) const {
    double value{};
    auto const type = get_entry_type(key);
    return (type == RecordEntry::TYPE_DOUBLE || type == RecordEntry::TYPE_UNKNOWN)
            && get_entry_size(key) == sizeof(value)
            && get_record(key, value)
           ? value
           : double{};
  }

  [[nodiscard]] auto encode(std::string_view prefix = {}) const -> std::optional<std::vector<char>>;
  [[nodiscard]] bool decode(Bytes bytes, std::string_view prefix = {});
  [[nodiscard]] bool read_from_file(std::string_view path, std::string_view prefix = header);
  using Verify = std::function_ref<bool(RecordBuffer const&)>;
  [[nodiscard]] bool write_to_file(
    std::string_view   path,
    std::string_view      prefix  = header,
    bool                  durable = true,
    std::optional<Verify> verify  = {}
  ) const;
};
}  // namespace engine::record
