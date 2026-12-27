export module dnc.engine.script.file;
import std;
import dnc.engine.core.type;
import dnc.engine.asset.unicode;

export namespace engine::text {
enum class CodePage : std::uint16_t { system = 0, shift_jis = 932, utf8 = 65001, utf16_le = 1200, utf16_be = 1201 };
}  // namespace engine::text

export namespace engine::script {
enum class ByteOrder : std::uint8_t { little, big };

struct WriteTarget {
  std::wstring_view path, allowed_root;
};

class ScriptTextFile {
  std::vector<std::wstring> lines_;
  io::File                  output_;
  std::uint64_t             size_{};
  text::Encoding            encoding_{text::Encoding::utf8};
  bool                      crlf_{true};

 public:
  [[nodiscard]] auto open_read(std::wstring_view path) -> bool;
  [[nodiscard]] auto open_bytes(std::span<std::byte const> bytes) -> bool;
  [[nodiscard]] auto open_write(WriteTarget target) -> bool;
  [[nodiscard]] auto store() -> bool;

  void close() { output_ = {}; }

  [[nodiscard]] auto size() const noexcept -> std::uint64_t { return size_; }

  [[nodiscard]] auto line_count() const noexcept -> std::size_t { return lines_.size(); }

  [[nodiscard]] auto encoding() const noexcept -> text::Encoding { return encoding_; }

  [[nodiscard]] auto uses_crlf() const noexcept -> bool { return crlf_; }

  [[nodiscard]] auto line(int one_based) const noexcept -> std::wstring_view {
    if (one_based <= 0 || static_cast<std::size_t>(one_based) > lines_.size()) return {};
    return lines_[static_cast<std::size_t>(one_based - 1)];
  }

  void set_line(int one_based, std::wstring line) {
    if (one_based > 0 && std::cmp_less_equal(one_based, lines_.size()))
      lines_[static_cast<std::size_t>(one_based - 1)] = std::move(line);
  }

  void add_line(std::wstring line) { lines_.push_back(std::move(line)); }

  void clear_lines() {
    lines_.clear();
    encoding_ = text::Encoding::utf8;
    crlf_     = true;
  }
};

class ScriptBinaryFile {
  std::vector<std::byte> bytes_;
  std::size_t            cursor_{};
  ByteOrder              order_{};

  template<class U>
  auto read_unsigned() noexcept -> U {
    auto input = read_bytes(sizeof(U));
    if (input.empty()) return {};
    U n;
    std::memcpy(&n, input.data(), sizeof n);
    if constexpr (sizeof(U) > 1)
      if ((order_ == ByteOrder::big) != (std::endian::native == std::endian::big)) return std::byteswap(n);
    return n;
  }

 public:
  [[nodiscard]] auto open_read(std::wstring_view path) -> bool;

  void open_bytes(std::vector<std::byte> bytes) {
    bytes_ = std::move(bytes);
    cursor_ = 0;
  }

  void close() {
    bytes_.clear();
    cursor_ = 0;
  }

  [[nodiscard]] auto size() const noexcept -> std::size_t { return bytes_.size(); }

  [[nodiscard]] auto position() const noexcept -> std::size_t { return cursor_; }

  void seek(std::size_t pos) noexcept { cursor_ = std::min(size(), pos); }

  [[nodiscard]] auto readable(std::size_t n) const noexcept -> bool { return n <= size() - cursor_; }

  void set_byte_order(ByteOrder order) noexcept { order_ = order; }

  [[nodiscard]] auto byte_order() const noexcept -> ByteOrder { return order_; }

  auto read_bytes(std::size_t n) noexcept -> std::span<std::byte const> {
    if (!readable(n)) return {};
    return std::span(bytes_).subspan(std::exchange(cursor_, cursor_ + n), n);
  }

  auto read_string(std::size_t bytes, text::CodePage page) -> std::wstring;

  auto read_bool() noexcept -> bool { return read_u8() != 0; }

  auto read_u8() noexcept -> std::uint8_t { return read_unsigned<std::uint8_t>(); }

  auto read_i8() noexcept -> std::int8_t { return std::bit_cast<std::int8_t>(read_u8()); }

  auto read_u16() noexcept -> std::uint16_t { return read_unsigned<std::uint16_t>(); }

  auto read_i16() noexcept -> std::int16_t { return std::bit_cast<std::int16_t>(read_u16()); }

  auto read_u32() noexcept -> std::uint32_t { return read_unsigned<std::uint32_t>(); }

  auto read_i32() noexcept -> std::int32_t { return std::bit_cast<std::int32_t>(read_u32()); }

  auto read_u64() noexcept -> std::uint64_t { return read_unsigned<std::uint64_t>(); }

  auto read_i64() noexcept -> std::int64_t { return std::bit_cast<std::int64_t>(read_u64()); }

  auto read_f32() noexcept -> float { return std::bit_cast<float>(read_u32()); }

  auto read_f64() noexcept -> double { return std::bit_cast<double>(read_u64()); }
};
}  // namespace engine::script
