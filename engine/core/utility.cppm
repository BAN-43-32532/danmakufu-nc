export module dnc.engine.core.utility;
import std;
import dnc.engine.assets.unicode;
import dnc.engine.core.log;
import dnc.engine.core.vfs;

export namespace engine::utility {
[[nodiscard]] auto split(std::wstring_view source, std::wstring_view separators) -> std::vector<std::wstring>;
[[nodiscard]] auto split(std::string_view source, std::string_view separators) -> std::vector<std::string>;

struct ReplaceBytes {
  std::string_view source{}, pattern{}, replacement{};
  int              count{std::numeric_limits<int>::max()}, first{}, last{};
};

[[nodiscard]] std::string  replace(ReplaceBytes spec);
[[nodiscard]] std::wstring ascii_case(std::wstring_view value, bool upper);

[[nodiscard]] constexpr bool lead(unsigned char ch) noexcept {
  return (ch >= 0x81 && ch <= 0x9f) || (ch >= 0xe0 && ch <= 0xfc);
}

template<class T>
requires(std::same_as<T, int> || std::same_as<T, double>) [[nodiscard]] T number(std::string_view input) {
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
[[nodiscard]] T number(std::wstring_view input) {
  std::string ascii;
  for (auto ch: input) {
    if (ch > 127) break;
    ascii += static_cast<char>(ch);
  }
  return number<T>(ascii);
}

[[nodiscard]] std::wstring error(int code);
[[nodiscard]] std::wstring parse_error(std::wstring_view path, int line, std::wstring_view detail);

class PathProperty {
 public:
  [[nodiscard]] static std::wstring get_file_directory(std::wstring const& path) {
    auto p = vfs::split_path(path);
    return std::wstring(p.drive) + std::wstring(p.dir);
  }

  [[nodiscard]] static std::wstring get_directory_name(std::wstring const& path) {
    std::wstring              dir  = replace_yen_to_slash(get_file_directory(path));
    std::vector<std::wstring> strs = split(dir, L"/");
    return strs.empty() ? std::wstring{} : strs.back();
  }

  [[nodiscard]] static std::wstring get_file_name(std::wstring const& path) {
    auto p = vfs::split_path(path);
    return std::wstring(p.name) + std::wstring(p.ext);
  }

  [[nodiscard]] static std::wstring get_drive_name(std::wstring const& path) {
    return std::wstring(vfs::split_path(path).drive);
  }

  [[nodiscard]] static std::wstring get_file_name_without_extension(std::wstring const& path) {
    return std::wstring(vfs::split_path(path).name);
  }

  [[nodiscard]] static std::wstring get_file_extension(std::wstring const& path) {
    return std::wstring(vfs::split_path(path).ext);
  }

  [[nodiscard]] static std::wstring get_module_name() { return get_file_name_without_extension(vfs::module_path()); }

  [[nodiscard]] static std::wstring reduce_module_directory(std::wstring_view path) {
    return engine::log::sanitize_path({.path = path, .root = get_module_directory()});
  }

  [[nodiscard]] static std::wstring get_module_directory() { return get_file_directory(vfs::module_path()); }

  [[nodiscard]] static std::wstring get_directory_without_module_directory(std::wstring const& path) {
    std::wstring res        = get_file_directory(path);
    std::wstring dir_module = get_module_directory();
    if (res.starts_with(dir_module)) { res = res.substr(dir_module.size()); }
    return res;
  }

  [[nodiscard]] static std::wstring get_path_without_module_directory(std::wstring const& path) {
    std::wstring dir_module = replace_yen_to_slash(get_module_directory());
    std::wstring res        = replace_yen_to_slash(canonicalize(path));
    if (res.starts_with(dir_module)) { res = res.substr(dir_module.size()); }
    return res;
  }

  [[nodiscard]] static std::wstring get_relative_directory(std::wstring const& from, std::wstring_view to);

  [[nodiscard]] static std::wstring replace_yen_to_slash(std::wstring path) {
    std::ranges::replace(path, L'\\', L'/');
    return path;
  }

  [[nodiscard]] static std::wstring canonicalize(std::wstring const& path);

  [[nodiscard]] static std::wstring get_unique(std::wstring src_path) {
    if (src_path.empty()) return {};
    std::ranges::replace(src_path, L'/', L'\\');
    return replace_yen_to_slash(canonicalize(src_path));
  }
};
class Scanner;

class Token {
  friend Scanner;

 public:
  enum Type : std::uint8_t {
    TK_UNKNOWN,
    TK_EOF,
    TK_NEWLINE,
    TK_ID,
    TK_INT,
    TK_REAL,
    TK_STRING,

    TK_OPENP,
    TK_CLOSEP,
    TK_OPENB,
    TK_CLOSEB,
    TK_OPENC,
    TK_CLOSEC,
    TK_SHARP,
    TK_PIPE,
    TK_AMPERSAND,

    TK_COMMA,
    TK_PERIOD,
    TK_EQUAL,
    TK_ASTERISK,
    TK_SLASH,
    TK_COLON,
    TK_SEMICOLON,
    TK_TILDE,
    TK_EXCLAMATION,
    TK_PLUS,
    TK_MINUS,
    TK_LESS,
    TK_GREATER,
  };

  bool has_error() const { return error_ && !error_->empty(); }

  Type type_code() { return type_; }

  std::wstring& element_at_index() { return element_; }

  std::string get_element_a();

  int get_start_pointer() { return pos_start_; }

  int get_end_pointer() { return pos_end_; }

  int           get_integer();
  double        get_real();
  bool          get_boolean();
  std::wstring  get_string();
  std::wstring& get_identifier();

  std::string get_string_a();
  std::string get_identifier_a();

 protected:
  std::shared_ptr<std::wstring> error_;

  void fail(std::wstring_view text) {
    if (!error_) error_ = std::make_unique<std::wstring>();
    if (error_->empty()) *error_ = text;
  }

  Type         type_{TK_UNKNOWN};
  std::wstring element_;
  int          pos_start_{};
  int          pos_end_{};
};

class Scanner {
  std::wstring source_;
  int          pointer_{2};
  Token        token_;
  bool         b_permit_sign_number_{true};
  void         skip_comment_text();
  void         skip_space();

  void signal_scan_failure(std::wstring_view text) { token_.fail(text); }

  [[nodiscard]] wchar_t current_unit() const noexcept;
  wchar_t               next_unit();

 public:
  explicit Scanner(std::span<char const> bytes);

  explicit Scanner(std::string const& str): Scanner(std::span(str)) {}

  explicit Scanner(std::vector<char> const& bytes): Scanner(std::span(bytes)) {}

  explicit Scanner(std::wstring const& text);

  Scanner(char const* str, int length):
    Scanner(str && length > 0 ? std::span(str, static_cast<std::size_t>(length)) : std::span<char const>{}) {}

  void set_permit_sign_number(bool enabled) { b_permit_sign_number_ = enabled; }

  [[nodiscard]] int get_encoding() const noexcept { return 2; }

  Token& current_token_view() { return token_; }

  Token&             advance_to_next(bool materialize = true);
  [[nodiscard]] bool has_next();

  void fail_scan(std::wstring_view text) { signal_scan_failure(text); }

  [[nodiscard]] bool has_error() const { return token_.has_error(); }

  [[nodiscard]] std::wstring const& error_message_text() const { return *token_.error_; }

  void              check_type(Token& tok, Token::Type type);
  void              check_identifier(Token& tok, std::wstring_view id);
  [[nodiscard]] int line_index_now() const;

  [[nodiscard]] int get_current_pointer() const noexcept { return pointer_; }

  void set_current_pointer(int pos);

  void set_pointer_begin() { pointer_ = 2; }

  [[nodiscard]] std::wstring get_string(int start, int end);
};

class PropertyFile {
  std::map<std::wstring, std::wstring, std::less<>> values_;
  int                                               line_{};
  std::wstring                                      issue_;

 public:
  [[nodiscard]] bool parse(std::span<char const> data);
  [[nodiscard]] bool load(std::wstring const& path);

  [[nodiscard]] int line() const noexcept { return line_; }

  [[nodiscard]] auto const& issue() const noexcept { return issue_; }

  [[nodiscard]] bool has_property(std::wstring_view key) const { return values_.contains(key); }

  [[nodiscard]] std::wstring get_string(std::wstring_view key, std::wstring const& fallback = {}) const;
  [[nodiscard]] int          get_integer(std::wstring_view key, int fallback = 0) const;
  [[nodiscard]] double       get_real(std::wstring_view key, double fallback = 0) const;
};
}  // namespace engine::utility
