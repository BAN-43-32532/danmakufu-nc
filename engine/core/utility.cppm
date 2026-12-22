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
  [[nodiscard]] static std::wstring GetFileDirectory(std::wstring const& path) {
    auto p = vfs::split_path(path);
    return std::wstring(p.drive) + std::wstring(p.dir);
  }

  [[nodiscard]] static std::wstring GetDirectoryName(std::wstring const& path) {
    std::wstring              dir  = ReplaceYenToSlash(GetFileDirectory(path));
    std::vector<std::wstring> strs = split(dir, L"/");
    return strs.empty() ? std::wstring{} : strs.back();
  }

  [[nodiscard]] static std::wstring GetFileName(std::wstring const& path) {
    auto p = vfs::split_path(path);
    return std::wstring(p.name) + std::wstring(p.ext);
  }

  [[nodiscard]] static std::wstring GetDriveName(std::wstring const& path) {
    return std::wstring(vfs::split_path(path).drive);
  }

  [[nodiscard]] static std::wstring GetFileNameWithoutExtension(std::wstring const& path) {
    return std::wstring(vfs::split_path(path).name);
  }

  [[nodiscard]] static std::wstring GetFileExtension(std::wstring const& path) {
    return std::wstring(vfs::split_path(path).ext);
  }

  [[nodiscard]] static std::wstring GetModuleName() { return GetFileNameWithoutExtension(vfs::module_path()); }

  [[nodiscard]] static std::wstring ReduceModuleDirectory(std::wstring_view path) {
    return engine::log::sanitize_path(path, GetModuleDirectory());
  }

  [[nodiscard]] static std::wstring GetModuleDirectory() { return GetFileDirectory(vfs::module_path()); }

  [[nodiscard]] static std::wstring GetDirectoryWithoutModuleDirectory(std::wstring const& path) {
    std::wstring res       = GetFileDirectory(path);
    std::wstring dirModule = GetModuleDirectory();
    if (res.starts_with(dirModule)) { res = res.substr(dirModule.size()); }
    return res;
  }

  [[nodiscard]] static std::wstring GetPathWithoutModuleDirectory(std::wstring const& path) {
    std::wstring dirModule = ReplaceYenToSlash(GetModuleDirectory());
    std::wstring res       = ReplaceYenToSlash(Canonicalize(path));
    if (res.starts_with(dirModule)) { res = res.substr(dirModule.size()); }
    return res;
  }

  [[nodiscard]] static std::wstring GetRelativeDirectory(std::wstring const& from, std::wstring_view to);

  [[nodiscard]] static std::wstring ReplaceYenToSlash(std::wstring path) {
    std::ranges::replace(path, L'\\', L'/');
    return path;
  }

  [[nodiscard]] static std::wstring Canonicalize(std::wstring const& path);

  [[nodiscard]] static std::wstring GetUnique(std::wstring srcPath) {
    if (srcPath.empty()) return {};
    std::ranges::replace(srcPath, L'/', L'\\');
    return ReplaceYenToSlash(Canonicalize(srcPath));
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

  bool HasError() const { return error_ && !error_->empty(); }

  Type GetType() { return type_; }

  std::wstring& GetElement() { return element_; }

  std::string GetElementA();

  int GetStartPointer() { return posStart_; }

  int GetEndPointer() { return posEnd_; }

  int           GetInteger();
  double        GetReal();
  bool          GetBoolean();
  std::wstring  GetString();
  std::wstring& GetIdentifier();

  std::string GetStringA();
  std::string GetIdentifierA();

 protected:
  std::shared_ptr<std::wstring> error_;

  void fail(std::wstring_view text) {
    if (!error_) error_ = std::make_unique<std::wstring>();
    if (error_->empty()) *error_ = text;
  }

  Type         type_{TK_UNKNOWN};
  std::wstring element_;
  int          posStart_{};
  int          posEnd_{};
};

class Scanner {
  std::wstring source_;
  int          pointer_{2};
  Token        token_;
  bool         bPermitSignNumber_{true};
  void         skipComment();
  void         skipSpace();

  void raiseError(std::wstring_view text) { token_.fail(text); }

  [[nodiscard]] wchar_t currentChar() const noexcept;
  wchar_t               nextChar();

 public:
  explicit Scanner(std::span<char const> bytes);

  explicit Scanner(std::string const& str): Scanner(std::span(str)) {}

  explicit Scanner(std::vector<char> const& bytes): Scanner(std::span(bytes)) {}

  explicit Scanner(std::wstring const& text);

  Scanner(char const* str, int length):
    Scanner(str && length > 0 ? std::span(str, static_cast<std::size_t>(length)) : std::span<char const>{}) {}

  void SetPermitSignNumber(bool enabled) { bPermitSignNumber_ = enabled; }

  [[nodiscard]] int GetEncoding() const noexcept { return 2; }

  Token& GetToken() { return token_; }

  Token&             Next(bool materialize = true);
  [[nodiscard]] bool HasNext();

  void Fail(std::wstring_view text) { raiseError(text); }

  [[nodiscard]] bool HasError() const { return token_.HasError(); }

  [[nodiscard]] std::wstring const& GetErrorMessage() const { return *token_.error_; }

  void              CheckType(Token& tok, Token::Type type);
  void              CheckIdentifer(Token& tok, std::wstring_view id);
  [[nodiscard]] int GetCurrentLine() const;

  [[nodiscard]] int GetCurrentPointer() const noexcept { return pointer_; }

  void SetCurrentPointer(int pos);

  void SetPointerBegin() { pointer_ = 2; }

  [[nodiscard]] std::wstring GetString(int start, int end);
  [[nodiscard]] bool         CompareMemory(int start, int end, char const* data) const;
};

class PropertyFile {
  std::map<std::wstring, std::wstring, std::less<>> values_;
  int                                               line_{};
  std::wstring                                      issue_;

 public:
  [[nodiscard]] bool parse(std::span<char const> data);
  [[nodiscard]] bool Load(std::wstring const& path);

  [[nodiscard]] int line() const noexcept { return line_; }

  [[nodiscard]] auto const& issue() const noexcept { return issue_; }

  [[nodiscard]] bool HasProperty(std::wstring_view key) const { return values_.contains(key); }

  [[nodiscard]] std::wstring GetString(std::wstring_view key, std::wstring const& fallback = {}) const;
  [[nodiscard]] int          GetInteger(std::wstring_view key, int fallback = 0) const;
  [[nodiscard]] double       GetReal(std::wstring_view key, double fallback = 0) const;
};
}  // namespace engine::utility
