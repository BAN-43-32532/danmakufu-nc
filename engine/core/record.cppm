export module dnc.engine.core.record;
import std;
import dnc.engine.session.content;

export namespace engine::record {
inline constexpr std::string_view header = "RecordBufferFile";
using Bytes                              = std::span<char const>;

class ByteBuffer {
  std::vector<char> owned_;
  std::span<char>   local_;
  std::size_t       size_{}, cursor_{};
  char              empty_{};

 public:
  ByteBuffer() = default;

  ByteBuffer(ByteBuffer const& other) { Copy(other); }

  ByteBuffer& operator=(ByteBuffer const& other) {
    Copy(other);
    return *this;
  }

  ByteBuffer(ByteBuffer&& other) noexcept:
    owned_(std::move(other.owned_)),
    local_(std::exchange(other.local_, {})),
    size_(std::exchange(other.size_, 0)),
    cursor_(std::exchange(other.cursor_, 0)) {}

  ByteBuffer& operator=(ByteBuffer&& other) noexcept;
  ~ByteBuffer() = default;
  void Copy(ByteBuffer const& other);
  void Clear() noexcept;
  void Attach(char* buffer, int count) noexcept;
  void Seek(int offset) noexcept;
  bool SetSize(int size);

  [[nodiscard]] int GetOffset() const noexcept { return static_cast<int>(cursor_); }

  [[nodiscard]] int GetSize() const noexcept { return static_cast<int>(size_); }

  [[nodiscard]] char* GetPointer(int offset = 0) noexcept;
  [[nodiscard]] Bytes bytes() const noexcept;
  std::size_t         Write(void const* data, std::size_t length);
  std::size_t         Read(void* data, std::size_t length) noexcept;

  bool WriteInteger(int value) { return Write(&value, sizeof(value)) == sizeof(value); }

  [[nodiscard]] int ReadInteger() noexcept {
    int value{};
    return Read(&value, sizeof(value)) == sizeof(value) ? value : 0;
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

[[nodiscard]] auto mount(
  content::Catalog&           catalog,
  vfs::FileSystem&            files,
  std::atomic<std::uint64_t>& epoch,
  std::wstring const&         path,
  std::wstring&               conflict,
  std::uint64_t*              confirmed
) -> result<bool>;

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

  [[nodiscard]] ByteBuffer& GetBufferRef() noexcept { return buffer; }
};

class RecordBuffer {
  std::map<std::string, RecordEntry, std::less<>> entries_;

 public:
  void Clear() { entries_.clear(); }

  [[nodiscard]] int GetEntryCount() const noexcept { return static_cast<int>(entries_.size()); }

  [[nodiscard]] bool IsExists(std::string_view key) const { return entries_.contains(key); }

  [[nodiscard]] auto               GetKeyList() const -> std::vector<std::string>;
  [[nodiscard]] RecordEntry*       GetEntry(std::string_view key);
  [[nodiscard]] RecordEntry const* GetEntry(std::string_view key) const;
  [[nodiscard]] int                GetEntryType(std::string_view key) const;
  [[nodiscard]] int                GetEntrySize(std::string_view key) const;
  [[nodiscard]] bool               GetRecord(std::string_view key, void* output, std::size_t size) const;

  template<class T>
  requires std::is_trivially_copyable_v<T> [[nodiscard]] bool GetRecord(std::string_view key, T& value) const {
    return GetRecord(key, &value, sizeof(value));
  }

  bool SetRecord(int type, std::string key, void const* data, std::size_t size);

  bool SetRecord(std::string key, void const* data, std::size_t size) {
    return SetRecord(RecordEntry::TYPE_UNKNOWN, std::move(key), data, size);
  }

  [[nodiscard]] std::string  GetRecordAsStringA(std::string_view key) const;
  [[nodiscard]] std::wstring GetRecordAsStringW(std::string_view key) const;

  bool SetRecordAsStringA(std::string key, std::string_view text) {
    return SetRecord(RecordEntry::TYPE_STRING_A, std::move(key), text.data(), text.size());
  }

  bool SetRecordAsStringW(std::string key, std::wstring_view text) {
    return SetRecord(RecordEntry::TYPE_STRING_W, std::move(key), text.data(), text.size() * sizeof(wchar_t));
  }

  bool               SetRecordAsRecordBuffer(std::string key, RecordBuffer const& value);
  [[nodiscard]] bool GetRecordAsRecordBuffer(std::string_view key, RecordBuffer& value) const;

  bool SetRecordAsBoolean(std::string key, bool value) {
    return SetRecord(RecordEntry::TYPE_BOOLEAN, std::move(key), &value, sizeof(value));
  }

  [[nodiscard]] bool GetRecordAsBoolean(std::string_view key) const {
    bool value{};
    return GetEntryType(key) == RecordEntry::TYPE_BOOLEAN && GetRecord(key, value) ? value : bool{};
  }

  bool SetRecordAsInteger(std::string key, int value) {
    return SetRecord(RecordEntry::TYPE_INTEGER, std::move(key), &value, sizeof(value));
  }

  [[nodiscard]] int GetRecordAsInteger(std::string_view key) const {
    int value{};
    return GetEntryType(key) == RecordEntry::TYPE_INTEGER && GetRecord(key, value) ? value : int{};
  }

  bool SetRecordAsFloat(std::string key, float value) {
    return SetRecord(RecordEntry::TYPE_FLOAT, std::move(key), &value, sizeof(value));
  }

  [[nodiscard]] float GetRecordAsFloat(std::string_view key) const {
    float value{};
    return GetEntryType(key) == RecordEntry::TYPE_FLOAT && GetRecord(key, value) ? value : float{};
  }

  bool SetRecordAsDouble(std::string key, double value) {
    return SetRecord(RecordEntry::TYPE_DOUBLE, std::move(key), &value, sizeof(value));
  }

  [[nodiscard]] double GetRecordAsDouble(std::string_view key) const {
    double value{};
    return GetEntryType(key) == RecordEntry::TYPE_DOUBLE && GetRecord(key, value) ? value : double{};
  }

  [[nodiscard]] auto encode(std::string_view prefix = {}) const -> std::optional<std::vector<char>>;
  [[nodiscard]] bool decode(Bytes bytes, std::string_view prefix = {});
  [[nodiscard]] bool ReadFromFile(std::wstring const& path, std::string_view prefix = header);
  using Verify = std::function_ref<bool(RecordBuffer const&)>;
  [[nodiscard]] bool WriteToFile(
    std::wstring const&   path,
    std::string_view      prefix  = header,
    bool                  durable = true,
    std::optional<Verify> verify  = {}
  ) const;
};
}  // namespace engine::record
