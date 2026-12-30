module;
#ifdef _WIN32
#  include <version>
#  include <shlwapi.h>
#  include <windows.h>
#endif
module dnc.engine.core.utility;
import std;
import dnc.engine.core.directory;
import dnc.engine.core.type;
import dnc.engine.asset.unicode;
import dnc.engine.core.vfs;

namespace engine::utility {
namespace {
auto script_page() noexcept -> unsigned {
  return text::script_codepage() == text::CodepagePreference::cp936 ? 936u : 932u;
}
}  // namespace

auto split(std::wstring_view source, std::wstring_view separators) -> std::vector<std::wstring> {
  std::vector<std::wstring> result;
  while (!source.empty()) {
    auto first = source.find_first_not_of(separators);
    if (first == source.npos) break;
    source.remove_prefix(first);
    auto next = source.find_first_of(separators);
    result.emplace_back(source.substr(0, next));
    if (next == source.npos) break;
    source.remove_prefix(next + 1);
  }
  return result;
}

auto split(std::string_view source, std::string_view separators) -> std::vector<std::string> {
  return split(text::from_codepage(source, script_page()), text::from_codepage(separators, script_page()))
       | std::views::transform([](auto const& s) { return text::to_codepage(s, script_page()); })
       | std::ranges::to<std::vector>();
}

auto split_pattern(std::wstring_view source, std::wstring_view pattern) -> std::vector<std::wstring> {
  std::vector<std::wstring> result;
  if (pattern.empty()) {
    result.emplace_back(source);
    return result;
  }
  std::size_t begin{};
  for (std::size_t found; (found = source.find(pattern, begin)) != source.npos;) {
    result.emplace_back(source.substr(begin, found - begin));
    begin = found + pattern.size();
  }
  result.emplace_back(source.substr(begin));
  return result;
}

auto replace(ReplaceBytes spec) -> std::string {
  auto [s, p, r, count, first, last] = spec;
  if (p.empty() || first < 0) return std::string(s);
  std::string value;
  std::size_t start{}, pos = static_cast<std::size_t>(first);
  auto        end = last > 0 ? static_cast<std::size_t>(last) : s.size();
  while ((pos = s.find(p, pos)) != s.npos && pos < end) {
    if (pos && p.size() == 1 && lead(static_cast<unsigned char>(s[pos - 1]))) {
      ++pos;
      continue;
    }
    value.append(s.substr(start, pos - start));
    value.append(r);
    pos  += p.size();
    start = pos;
    if (count <= 1) break;
    --count;
  }
  value.append(s.substr(start));
  return value;
}

auto ascii_case(std::string_view value, bool upper) -> std::string {
  std::string result(value);
  for (auto& c: result) {
    if (upper && c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
    if (!upper && c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
  }
  return result;
}

auto PathProperty::canonicalize(std::string_view path) -> std::string {
#ifdef _WIN32
  auto         native = io::native_path(path);
  std::wstring result(MAX_PATH, L'\0');
  if (native.size() < MAX_PATH && PathCanonicalizeW(result.data(), native.c_str())) return io::utf8_path(result.data());
#endif
  return vfs::canonicalize_path(path);
}

namespace {
auto equal_path(std::string_view a, std::string_view b) -> bool {
  if (a == b) return true;
#ifdef _WIN32
  auto left  = io::native_path(a);
  auto right = io::native_path(b);
  return !left.empty()
      && !right.empty()
      && CompareStringOrdinal(left.c_str(), -1, right.c_str(), -1, TRUE) == CSTR_EQUAL;
#else
  return ascii_case(a, true) == ascii_case(b, true);
#endif
}

auto strip_module(std::string path) -> std::string {
  auto dir        = PathProperty::replace_yen_to_slash(PathProperty::module_directory());
  auto normalized = PathProperty::replace_yen_to_slash(path);
  if (!dir.empty() && equal_path(std::string_view{normalized}.substr(0, dir.size()), dir)) path.erase(0, dir.size());
  return path;
}
}  // namespace

auto PathProperty::get_directory_without_module_directory(std::string_view path) -> std::string {
  return strip_module(get_file_directory(path));
}

auto PathProperty::get_path_without_module_directory(std::string_view path) -> std::string {
  return strip_module(replace_yen_to_slash(canonicalize(path)));
}

auto PathProperty::get_relative_directory(RelativePath paths) -> std::string {
  auto const [from, to] = paths;
#ifdef _WIN32
  auto         start    = io::native_path(from);
  auto         end_path = io::native_path(to);
  std::wstring result(MAX_PATH, L'\0');
  if (
    start.size() < MAX_PATH
    && end_path.size() < MAX_PATH
    && PathRelativePathToW(
      result.data(), start.c_str(), FILE_ATTRIBUTE_DIRECTORY, end_path.c_str(), FILE_ATTRIBUTE_DIRECTORY
    )
  )
    return get_file_directory(io::utf8_path(result.data()));

#endif
  auto const canon_from = vfs::canonicalize_path(from);
  auto const canon_to   = vfs::canonicalize_path(to);
  auto const from_parts = vfs::split_path(canon_from);
  auto const to_parts   = vfs::split_path(canon_to);
  if (!equal_path(from_parts.drive, to_parts.drive)) return {};

  auto const split_segments = [](std::string_view value) {
    std::vector<std::string_view> segs;
    std::size_t                   pos{};
    while (pos < value.size()) {
      auto const next = value.find_first_of("\\/", pos);
      auto const end  = next == value.npos ? value.size() : next;
      if (end > pos) segs.push_back(value.substr(pos, end - pos));
      if (next == value.npos) break;
      pos = next + 1;
    }
    return segs;
  };
  auto const from_segs = split_segments(
    from_parts.dir.size() < canon_from.size() - from_parts.drive.size()
      ? std::string_view(canon_from).substr(from_parts.drive.size())
      : std::string_view(from_parts.dir)
  );
  auto const  to_segs = split_segments(to_parts.dir);
  std::size_t common{};
  while (common < from_segs.size() && common < to_segs.size()) {
    auto const a = from_segs[common];
    auto const b = to_segs[common];
    if (!equal_path(a, b)) break;
    ++common;
  }
  std::string rel;
  if (common == from_segs.size()) rel = ".\\";
  else
    for (std::size_t i = common; i < from_segs.size(); ++i) rel += "..\\";
  for (std::size_t i = common; i < to_segs.size(); ++i) {
    rel += to_segs[i];
    rel += '\\';
  }
  return rel;
}

auto parse_error(std::string_view path, int line, std::string_view detail) -> std::string {
  return "Parse failed path["
       + std::string(path)
       + "] line["
       + std::to_string(line)
       + "] msg["
       + std::string(detail)
       + "]";
}

Scanner::Scanner(std::span<char const> bytes) {
  auto decoded = text::decode_text(std::as_bytes(bytes), text::script_codepage());
  if (!decoded || decoded->text.size() > static_cast<std::size_t>(std::numeric_limits<int>::max() / 2 - 2)) {
    fail_scan(L"Invalid text encoding");
    return;
  }
  source_ = std::move(decoded->text);
}

Scanner::Scanner(std::wstring const& text) {
  if (text.size() > static_cast<std::size_t>(std::numeric_limits<int>::max() / 2 - 2))
    fail_scan(L"Invalid text encoding");
  else source_ = text;
}

auto Scanner::current_unit() const noexcept -> wchar_t {
  auto pos = static_cast<std::size_t>(pointer_ / 2 - 1);
  return pos < source_.size() ? source_[pos] : 0;
}

auto Scanner::next_unit() -> wchar_t {
  if (!has_next()) {
    fail_scan(L"Scanner: End-of-file already reached.");
    return 0;
  }
  pointer_ += 2;
  return current_unit();
}

auto Scanner::skip_comment_text() -> void {
  while (true) {
    int pos_start = pointer_;
    skip_space();

    wchar_t ch = current_unit();

    if (ch == L'/') {
      int t_pos = pointer_;
      ch        = next_unit();
      if (ch == L'/') {
        while (ch != L'\r' && ch != L'\n' && has_next()) ch = next_unit();
      } else if (ch == L'*') {
        while (true) {
          ch = next_unit();
          if (has_error()) return;
          if (
            ch == L'*'
            && static_cast<std::size_t>(pointer_ / 2) < source_.size()
            && source_[static_cast<std::size_t>(pointer_ / 2)] == L'/'
          ) {
            next_unit();
            break;
          }
        }
        next_unit();
      } else {
        pointer_ = t_pos;
      }
    }

    if (pos_start == pointer_) break;
  }
}

auto Scanner::skip_space() -> void {
  wchar_t ch = current_unit();
  while (true) {
    if (ch != L' ' && ch != L'\t') break;
    ch = next_unit();
  }
}

auto Scanner::advance_to_next(bool materialize) -> Token& {
  if (!has_next()) {
    signal_scan_failure(L"Scanner::Next: End-of-file already reached.");
    token_.type_ = Token::tk_eof;
    return token_;
  }

  skip_comment_text();
  if (has_error()) {
    token_.type_ = Token::tk_eof;
    return token_;
  }

  wchar_t ch = current_unit();

  Token::Type type      = Token::tk_unknown;
  int         pos_start = pointer_;

  switch (ch) {
  case L'\0': type = Token::tk_eof; break;
  case L',':
    next_unit();
    type = Token::tk_comma;
    break;
  case L'.':
    next_unit();
    type = Token::tk_period;
    break;
  case L'=':
    next_unit();
    type = Token::tk_equal;
    break;
  case L'(':
    next_unit();
    type = Token::tk_openp;
    break;
  case L')':
    next_unit();
    type = Token::tk_closep;
    break;
  case L'[':
    next_unit();
    type = Token::tk_openb;
    break;
  case L']':
    next_unit();
    type = Token::tk_closeb;
    break;
  case L'{':
    next_unit();
    type = Token::tk_openc;
    break;
  case L'}':
    next_unit();
    type = Token::tk_closec;
    break;
  case L'*':
    next_unit();
    type = Token::tk_asterisk;
    break;
  case L'/':
    next_unit();
    type = Token::tk_slash;
    break;
  case L':':
    next_unit();
    type = Token::tk_colon;
    break;
  case L';':
    next_unit();
    type = Token::tk_semicolon;
    break;
  case L'~':
    next_unit();
    type = Token::tk_tilde;
    break;
  case L'!':
    next_unit();
    type = Token::tk_exclamation;
    break;
  case L'#':
    next_unit();
    type = Token::tk_sharp;
    break;
  case L'|':
    next_unit();
    type = Token::tk_pipe;
    break;
  case L'&':
    next_unit();
    type = Token::tk_ampersand;
    break;
  case L'<':
    next_unit();
    type = Token::tk_less;
    break;
  case L'>':
    next_unit();
    type = Token::tk_greater;
    break;

  case L'"': {
    ch = next_unit();

    wchar_t pre = ch;
    while (ch) {
      if (ch == L'"' && pre != L'\\') break;
      pre = ch;
      ch  = next_unit();
    }
    if (ch == L'"') next_unit();
    else {
      std::wstring error = get_string(pos_start, pointer_);
      std::wstring log   = L"Scanner::Next: End-of-file already reached. -> " + error;
      pointer_           = pos_start;
      signal_scan_failure(log);
      token_.type_ = Token::tk_eof;
      return token_;
    }
    type = Token::tk_string;
    break;
  }

  case L'\r':
  case L'\n':

    while (ch == L'\r' || ch == L'\n') ch = next_unit();
    type = Token::tk_newline;
    break;

  case L'+':
  case L'-': {
    if (ch == L'+') {
      ch   = next_unit();
      type = Token::tk_plus;

    } else if (ch == L'-') {
      ch   = next_unit();
      type = Token::tk_minus;
    }

    if (!b_permit_sign_number_ || !(ch >= L'0' && ch <= L'9')) break;
  }

    [[fallthrough]];
  default: {
    if (ch >= L'0' && ch <= L'9') {
      while (ch >= L'0' && ch <= L'9') ch = next_unit();
      type = Token::tk_int;
      if (ch == L'.') {
        ch = next_unit();
        while (ch >= L'0' && ch <= L'9') ch = next_unit();
        type = Token::tk_real;
      }

      if (ch == L'E' || ch == L'e') {
        ch = next_unit();
        while ((ch >= L'0' && ch <= L'9') || ch == L'-') ch = next_unit();
        type = Token::tk_real;
      }

    } else if (((ch >= L'A' && ch <= L'Z') || (ch >= L'a' && ch <= L'z')) || ch == L'_' || ch >= 0x80) {
      while (((ch >= L'A' && ch <= L'Z') || (ch >= L'a' && ch <= L'z'))
             || (ch >= L'0' && ch <= L'9')
             || ch == L'_'
             || ch >= 0x80)
        ch = next_unit();
      type = Token::tk_id;
    } else {
      next_unit();
      type = Token::tk_unknown;
    }

    break;
  }
  }

  token_.type_      = type;
  token_.pos_start_ = pos_start;
  token_.pos_end_   = pointer_;
  auto& text        = token_.element_;
  if (!materialize) {
    text.clear();
    return token_;
  }

  text = get_string(pos_start, pointer_);
  if (type == Token::tk_string) text = engine::text::replace_all({text, L"\\\"", L"\""});

  return token_;
}

auto Scanner::has_next() -> bool { return !has_error() && current_unit() != 0 && token_.type_code() != Token::tk_eof; }

auto Token::get_identifier() -> std::wstring& {
  if (type_ != tk_id) { fail(L"Token::GetIdentifier: Incorrect token type"); }
  return element_;
}

auto Token::get_string() -> std::wstring {
  if (type_ != tk_string || element_.size() < 2) {
    fail(L"Token::GetString: Incorrect token type");
    return {};
  }
  return element_.substr(1, element_.size() - 2);
}

auto Token::get_integer() -> int {
  if (type_ != tk_int) {
    fail(L"Token::GetInterger: Incorrect token type");
    return {};
  }
  return number<int>(element_);
}

auto Token::get_real() -> double {
  if (type_ != tk_real && type_ != tk_int) {
    fail(L"Token::GetReal: Incorrect token type");
    return {};
  }
  return number<double>(element_);
}

auto Token::get_boolean() -> bool { return element_ == L"true"; }

auto Token::get_string_a() -> std::string { return text::to_codepage(get_string(), script_page()); }

auto Token::get_identifier_a() -> std::string { return text::to_codepage(get_identifier(), script_page()); }

auto Token::get_element_a() -> std::string { return text::to_codepage(element_, script_page()); }

auto Scanner::check_type(Token& tok, Token::Type type) -> void {
  if (tok.type_ != type) fail_scan(L"CheckType error[" + tok.element_ + L"]:");
}

auto Scanner::check_identifier(Token& tok, std::wstring_view id) -> void {
  if (tok.type_ != Token::tk_id || tok.element_ != id) fail_scan(L"CheckID error[" + tok.element_ + L"]:");
}

auto Scanner::line_index_now() const -> int {
  return 1
       + static_cast<int>(
           std::ranges::count(std::wstring_view(source_).substr(0, static_cast<std::size_t>(pointer_ / 2 - 1)), L'\n')
       );
}

auto Scanner::set_current_pointer(int pos) -> void {
  if (pos < 2 || pos % 2 || std::cmp_greater(pos / 2 - 1, source_.size())) {
    fail_scan(L"Invalid text range");
    return;
  }
  pointer_ = pos;
}

auto Scanner::get_string(int start, int end) -> std::wstring {
  if (start < 2 || end < start || start % 2 || end % 2 || std::cmp_greater(end / 2 - 1, source_.size())) {
    fail_scan(L"Invalid text range");
    return {};
  }
  return source_.substr(static_cast<std::size_t>(start / 2 - 1), static_cast<std::size_t>((end - start) / 2));
}

auto PropertyFile::load(std::string_view path) -> bool {
  values_.clear();
  issue_.clear();
  line_  = 1;
  auto f = io::File::reader(io::native_path(path));
  if (!f) return false;
  auto n = f->size();
  if (!n || *n > std::numeric_limits<int>::max()) return false;
  std::vector<char> input(static_cast<std::size_t>(*n));
  return f->read_exact(0, std::as_writable_bytes(std::span(input))) && f->close() && parse(input);
}

auto Scanner::read_line() -> std::wstring_view {
  auto const start = static_cast<std::size_t>(pointer_ / 2 - 1);
  auto const end   = std::ranges::min(source_.find_first_of(L"\r\n", start), source_.size());
  pointer_         = static_cast<int>((end + 1) * 2);
  return std::wstring_view{source_}.substr(start, end - start);
}

auto PropertyFile::parse(std::span<char const> data) -> bool {
  values_.clear();
  issue_.clear();
  line_ = 1;
  Scanner scanner(data);
  while (scanner.has_next()) {
    line_       = scanner.line_index_now();
    auto& token = scanner.advance_to_next();
    if (token.type_code() != Token::tk_id) continue;
    auto key = token.element_at_index();
    while (true) {
      auto& part = scanner.advance_to_next();
      if (scanner.has_error() || part.type_code() == Token::tk_equal) break;
      key += part.element_at_index();
    }
    if (scanner.has_error()) break;
    auto value                  = text::trim_legacy_wide(scanner.read_line());
    values_[io::utf8_path(key)] = io::utf8_path(value);
  }
  if (!scanner.has_error()) return true;
  issue_ = io::utf8_path(scanner.error_message_text());
  values_.clear();
  return false;
}

auto PropertyFile::get_string(std::string_view key, std::string const& fallback) const -> std::string {
  auto it = values_.find(key);
  return it == values_.end() ? fallback : it->second;
}

auto PropertyFile::get_integer(std::string_view key, int fallback) const -> int {
  auto it = values_.find(key);
  return it == values_.end() ? fallback : number<int>(it->second);
}

auto PropertyFile::get_real(std::string_view key, double fallback) const -> double {
  auto it = values_.find(key);
  return it == values_.end() ? fallback : number<double>(it->second);
}
}  // namespace engine::utility
