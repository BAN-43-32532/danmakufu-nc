export module dnc.engine.core.utility;
import std;
import dnc.engine.core.directory;
import dnc.engine.asset.unicode;
import dnc.engine.core.log;
import dnc.engine.core.vfs;

namespace ranges = std::ranges;

export namespace engine::utility {
[[nodiscard]] auto split(std::wstring_view source, std::wstring_view separators) -> std::vector<std::wstring>;
[[nodiscard]] auto split(std::string_view source, std::string_view separators) -> std::vector<std::string>;
[[nodiscard]] auto split_pattern(std::wstring_view source, std::wstring_view pattern) -> std::vector<std::wstring>;

struct ReplaceBytes {
  std::string_view source{}, pattern{}, replacement{};
  int              count{std::numeric_limits<int>::max()}, first{}, last{};
};

[[nodiscard]] auto replace(ReplaceBytes spec) -> std::string;
[[nodiscard]] auto ascii_case(std::string_view value, bool upper) -> std::string;

[[nodiscard]] constexpr auto lead(unsigned char ch) noexcept -> bool {
  return (ch >= 0x81 && ch <= 0x9f) || (ch >= 0xe0 && ch <= 0xfc);
}

template<class T>
requires(std::same_as<T, int> || std::same_as<T, double>) [[nodiscard]] auto number(std::string_view input) -> T {
  auto i = input.find_first_not_of(" \r\n\t\v\f");
  if (i == input.npos) return {};
  input.remove_prefix(i);
  if (input.starts_with('+')) {
    input.remove_prefix(1);
    if (input.starts_with('-')) return {};
  }
  T    value{};
  auto parsed = std::from_chars(input.data(), input.data() + input.size(), value);
  if constexpr (std::same_as<T, int>) {
    if (parsed.ec == std::errc::result_out_of_range)
      return input.starts_with('-') ? std::numeric_limits<int>::min() : std::numeric_limits<int>::max();
  } else if (!std::isfinite(value)) return {};
  return parsed.ec == std::errc{} ? value : T{};
}

template<class T>
[[nodiscard]] auto number(std::wstring_view input) -> T {
  std::string ascii;
  for (auto ch: input) {
    if (ch > 127) break;
    ascii += static_cast<char>(ch);
  }
  return number<T>(ascii);
}

[[nodiscard]] auto parse_error(std::string_view path, int line, std::string_view detail) -> std::string;

class PathProperty {
 public:
  [[nodiscard]] static auto get_file_directory(std::string_view path) -> std::string {
    auto p = vfs::split_path(path);
    return std::string{p.drive}.append(p.dir);
  }

  [[nodiscard]] static auto get_directory_name(std::string_view path) -> std::string {
    auto dir = replace_yen_to_slash(get_file_directory(path));
    while (dir.ends_with('/')) dir.pop_back();
    return dir.substr(dir.rfind('/') + 1);
  }

  [[nodiscard]] static auto get_file_name(std::string_view path) -> std::string {
    auto p = vfs::split_path(path);
    return std::string{p.name}.append(p.ext);
  }

  [[nodiscard]] static auto get_drive_name(std::string_view path) -> std::string {
    return std::string{vfs::split_path(path).drive};
  }

  [[nodiscard]] static auto get_file_name_without_extension(std::string_view path) -> std::string {
    return std::string{vfs::split_path(path).name};
  }

  [[nodiscard]] static auto get_file_extension(std::string_view path) -> std::string {
    return std::string{vfs::split_path(path).ext};
  }

  [[nodiscard]] static auto module_directory() -> std::string { return get_file_directory(vfs::module_path()); }

  [[nodiscard]] static auto module_name() -> std::string { return get_file_name_without_extension(vfs::module_path()); }

  [[nodiscard]] static auto reduce_module_directory(std::string_view path) -> std::string {
    return log::sanitize_path({.path = path, .root = module_directory()});
  }

  [[nodiscard]] static auto get_directory_without_module_directory(std::string_view path) -> std::string;
  [[nodiscard]] static auto get_path_without_module_directory(std::string_view path) -> std::string;

  struct RelativePath {
    std::string_view from, to;
  };

  [[nodiscard]] static auto get_relative_directory(RelativePath paths) -> std::string;
  [[nodiscard]] static auto canonicalize(std::string_view path) -> std::string;

  [[nodiscard]] static auto replace_yen_to_slash(std::string_view path) -> std::string {
    std::string result{path};
    ranges::replace(result, '\\', '/');
    return result;
  }

  [[nodiscard]] static auto get_unique(std::string_view path) -> std::string {
    if (path.empty()) return {};
    std::string normalized{path};
    ranges::replace(normalized, '/', '\\');
    return replace_yen_to_slash(canonicalize(normalized));
  }

  // Adapters for script paths and native filesystem calls.
  [[nodiscard]] static auto get_module_directory() -> std::wstring { return io::wide_path(module_directory()); }

  [[nodiscard]] static auto get_file_directory(std::wstring_view path) -> std::wstring {
    return io::wide_path(get_file_directory(io::utf8_path(path)));
  }

  [[nodiscard]] static auto get_file_name(std::wstring_view path) -> std::wstring {
    return io::wide_path(get_file_name(io::utf8_path(path)));
  }

  [[nodiscard]] static auto reduce_module_directory(std::wstring_view path) -> std::wstring {
    return io::wide_path(reduce_module_directory(io::utf8_path(path)));
  }

  [[nodiscard]] static auto get_unique(std::wstring_view path) -> std::wstring {
    return io::wide_path(get_unique(io::utf8_path(path)));
  }
};
class Scanner;

class Token {
  friend Scanner;

 public:
  enum Type : std::uint8_t {
    tk_unknown,
    tk_eof,
    tk_newline,
    tk_id,
    tk_int,
    tk_real,
    tk_string,

    tk_openp,
    tk_closep,
    tk_openb,
    tk_closeb,
    tk_openc,
    tk_closec,
    tk_sharp,
    tk_pipe,
    tk_ampersand,

    tk_comma,
    tk_period,
    tk_equal,
    tk_asterisk,
    tk_slash,
    tk_colon,
    tk_semicolon,
    tk_tilde,
    tk_exclamation,
    tk_plus,
    tk_minus,
    tk_less,
    tk_greater,
  };

  auto has_error() const noexcept -> bool { return !error_.empty(); }

  auto type_code() -> Type { return type_; }

  auto element_at_index() -> std::wstring& { return element_; }

  auto get_element_a() -> std::string;

  auto get_start_pointer() -> int { return pos_start_; }

  auto get_end_pointer() -> int { return pos_end_; }

  auto get_integer() -> int;
  auto get_real() -> double;
  auto get_boolean() -> bool;
  auto get_string() -> std::wstring;
  auto get_identifier() -> std::wstring&;

  auto get_string_a() -> std::string;
  auto get_identifier_a() -> std::string;

 protected:
  std::wstring error_;

  auto fail(std::wstring_view text) -> void {
    if (error_.empty()) error_ = text;
  }

  Type         type_{tk_unknown};
  std::wstring element_;
  int          pos_start_{};
  int          pos_end_{};
};

class Scanner {
  std::wstring source_;
  int          pointer_{2};
  Token        token_;
  bool         b_permit_sign_number_{true};
  auto         skip_comment_text() -> void;
  auto         skip_space() -> void;

  auto signal_scan_failure(std::wstring_view text) -> void { token_.fail(text); }

  [[nodiscard]] auto current_unit() const noexcept -> wchar_t;
  auto               next_unit() -> wchar_t;

 public:
  [[nodiscard]] auto read_line() -> std::wstring_view;
  explicit Scanner(std::span<char const> bytes);

  explicit Scanner(std::string const& str): Scanner(std::span(str)) {}

  explicit Scanner(std::vector<char> const& bytes): Scanner(std::span(bytes)) {}

  explicit Scanner(std::wstring const& text);

  Scanner(char const* str, int length):
    Scanner(str && length > 0 ? std::span(str, static_cast<std::size_t>(length)) : std::span<char const>{}) {}

  auto set_permit_sign_number(bool enabled) -> void { b_permit_sign_number_ = enabled; }

  [[nodiscard]] auto get_encoding() const noexcept -> int { return 2; }

  auto current_token_view() -> Token& { return token_; }

  auto               advance_to_next(bool materialize = true) -> Token&;
  [[nodiscard]] auto has_next() -> bool;

  auto fail_scan(std::wstring_view text) -> void { signal_scan_failure(text); }

  [[nodiscard]] auto has_error() const -> bool { return token_.has_error(); }

  [[nodiscard]] auto error_message_text() const noexcept -> std::wstring const& { return token_.error_; }

  auto               check_type(Token& tok, Token::Type type) -> void;
  auto               check_identifier(Token& tok, std::wstring_view id) -> void;
  [[nodiscard]] auto line_index_now() const -> int;

  [[nodiscard]] auto get_current_pointer() const noexcept -> int { return pointer_; }

  auto set_current_pointer(int pos) -> void;

  auto set_pointer_begin() -> void { pointer_ = 2; }

  [[nodiscard]] auto get_string(int start, int end) -> std::wstring;
};

class PropertyFile {
  std::map<std::string, std::string, std::less<>> values_;
  int                                             line_{};
  std::string                                     issue_;

 public:
  [[nodiscard]] auto parse(std::span<char const> data) -> bool;
  [[nodiscard]] auto load(std::string_view path) -> bool;

  [[nodiscard]] auto line() const noexcept -> int { return line_; }

  [[nodiscard]] auto const& issue() const noexcept { return issue_; }

  [[nodiscard]] auto has_property(std::string_view key) const -> bool { return values_.contains(key); }

  [[nodiscard]] auto get_string(std::string_view key, std::string const& fallback = {}) const -> std::string;
  [[nodiscard]] auto get_integer(std::string_view key, int fallback = 0) const -> int;
  [[nodiscard]] auto get_real(std::string_view key, double fallback = 0) const -> double;
};
}  // namespace engine::utility
