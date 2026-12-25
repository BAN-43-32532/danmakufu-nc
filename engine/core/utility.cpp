module;
#include <version>
#include <shlwapi.h>
#include <windows.h>
module dnc.engine.core.utility;
import std;
import dnc.engine.core.type;
import dnc.engine.asset.unicode;
import dnc.engine.core.vfs;

namespace engine::utility {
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
  return split(text::from_codepage(source, 932), text::from_codepage(separators, 932))
       | std::views::transform([](auto const& s) { return text::to_codepage(s, 932); })
       | std::ranges::to<std::vector>();
}

std::string replace(ReplaceBytes spec) {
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

std::wstring ascii_case(std::wstring_view value, bool upper) {
  std::wstring result(value);
  for (auto& c: result) {
    if (upper && c >= L'a' && c <= L'z') c = static_cast<wchar_t>(c - 32);
    if (!upper && c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c + 32);
  }
  return result;
}

std::wstring PathProperty::canonicalize(std::wstring const& path) {
  std::array<wchar_t, MAX_PATH> result{};
  if (path.size() < MAX_PATH && PathCanonicalizeW(result.data(), path.c_str())) return result.data();
  return io::native_path(vfs::canonicalize_path(io::utf8_path(path)));
}

std::wstring PathProperty::get_directory_without_module_directory(std::wstring const& path) {
  std::wstring res        = get_file_directory(path);
  std::wstring dir_module = get_module_directory();
  auto         norm_res   = replace_yen_to_slash(res);
  auto         norm_mod   = replace_yen_to_slash(dir_module);
  if (
    !norm_mod.empty()
    && norm_res.size() >= norm_mod.size()
    && CompareStringOrdinal(
         norm_res.c_str(), static_cast<int>(norm_mod.size()), norm_mod.c_str(), static_cast<int>(norm_mod.size()), TRUE
       ) == CSTR_EQUAL
  ) {
    res = res.substr(dir_module.size());
  }
  return res;
}

std::wstring PathProperty::get_path_without_module_directory(std::wstring const& path) {
  std::wstring dir_module = replace_yen_to_slash(get_module_directory());
  std::wstring res        = replace_yen_to_slash(canonicalize(path));
  if (
    !dir_module.empty()
    && res.size() >= dir_module.size()
    && CompareStringOrdinal(
         res.c_str(), static_cast<int>(dir_module.size()), dir_module.c_str(), static_cast<int>(dir_module.size()), TRUE
       ) == CSTR_EQUAL
  ) {
    res = res.substr(dir_module.size());
  }
  return res;
}

std::wstring PathProperty::get_relative_directory(std::wstring const& from, std::wstring_view to) {
  std::array<wchar_t, MAX_PATH> result{};
  if (
    from.size() < MAX_PATH
    && to.size() < MAX_PATH
    && PathRelativePathToW(
      result.data(), from.c_str(), FILE_ATTRIBUTE_DIRECTORY, std::wstring(to).c_str(), FILE_ATTRIBUTE_DIRECTORY
    )
  )
    return get_file_directory(result.data());

  auto const canon_from = io::native_path(vfs::canonicalize_path(io::utf8_path(from)));
  auto const canon_to   = io::native_path(vfs::canonicalize_path(io::utf8_path(to)));
  auto const from_parts = parts(canon_from);
  auto const to_parts   = parts(canon_to);
  if (
    from_parts.drive.size() != to_parts.drive.size()
    || (!from_parts.drive.empty()
        && CompareStringOrdinal(
             from_parts.drive.data(),
             static_cast<int>(from_parts.drive.size()),
             to_parts.drive.data(),
             static_cast<int>(to_parts.drive.size()),
             TRUE
           )
             != CSTR_EQUAL)
  )
    return {};

  auto const split_segments = [](std::wstring_view value) {
    std::vector<std::wstring_view> segs;
    std::size_t                    pos{};
    while (pos < value.size()) {
      auto const next = value.find_first_of(L"\\/", pos);
      auto const end  = next == value.npos ? value.size() : next;
      if (end > pos) segs.push_back(value.substr(pos, end - pos));
      if (next == value.npos) break;
      pos = next + 1;
    }
    return segs;
  };
  auto const from_segs = split_segments(
    from_parts.dir.size() < canon_from.size() - from_parts.drive.size()
      ? std::wstring_view(canon_from).substr(from_parts.drive.size())
      : std::wstring_view(from_parts.dir)
  );
  auto const  to_segs = split_segments(to_parts.dir);
  std::size_t common{};
  while (common < from_segs.size() && common < to_segs.size()) {
    auto const a = from_segs[common];
    auto const b = to_segs[common];
    if (
      a.size() != b.size()
      || CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(), static_cast<int>(b.size()), TRUE)
           != CSTR_EQUAL
    )
      break;
    ++common;
  }
  std::wstring rel;
  if (common == from_segs.size()) rel = L".\\";
  else
    for (std::size_t i = common; i < from_segs.size(); ++i) rel += L"..\\";
  for (std::size_t i = common; i < to_segs.size(); ++i) {
    rel += to_segs[i];
    rel += L'\\';
  }
  return rel;
}

std::wstring error(int code) {
  constexpr std::array messages{L"Cannot open file", L"Parse failed", L"End of file error", L"Invalid index"};
  return code >= 0 && std::cmp_less(code, messages.size()) ? messages[code] : L"Unknown error";
}

std::wstring parse_error(std::wstring_view path, int line, std::wstring_view detail) {
  return L"Parse failed path["
       + std::wstring(path)
       + L"] line["
       + std::to_wstring(line)
       + L"] msg["
       + std::wstring(detail)
       + L"]";
}

Scanner::Scanner(std::span<char const> bytes) {
  auto decoded = text::decode_text(std::as_bytes(bytes), text::script_codepage());
  if (!decoded || decoded->text.size() > static_cast<std::size_t>(INT_MAX / 2 - 2)) {
    fail_scan(L"Invalid text encoding");
    return;
  }
  source_ = std::move(decoded->text);
}

Scanner::Scanner(std::wstring const& text) {
  if (text.size() > static_cast<std::size_t>(INT_MAX / 2 - 2)) fail_scan(L"Invalid text encoding");
  else source_ = text;
}

wchar_t Scanner::current_unit() const noexcept {
  auto pos = static_cast<std::size_t>(pointer_ / 2 - 1);
  return pos < source_.size() ? source_[pos] : 0;
}

wchar_t Scanner::next_unit() {
  if (!has_next()) {
    fail_scan(L"Scanner: End-of-file already reached.");
    return 0;
  }
  pointer_ += 2;
  return current_unit();
}

void Scanner::skip_comment_text() {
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
          if (ch == L'*') {
            ch = next_unit();
            if (ch == L'/') break;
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

void Scanner::skip_space() {
  wchar_t ch = current_unit();
  while (true) {
    if (ch != L' ' && ch != L'\t') break;
    ch = next_unit();
  }
}

Token& Scanner::advance_to_next(bool materialize) {
  if (!has_next()) {
    signal_scan_failure(L"Scanner::Next: End-of-file already reached.");
    token_.type_ = Token::TK_EOF;
    return token_;
  }

  skip_comment_text();
  if (has_error()) {
    token_.type_ = Token::TK_EOF;
    return token_;
  }

  wchar_t ch = current_unit();

  Token::Type type      = Token::TK_UNKNOWN;
  int         pos_start = pointer_;

  switch (ch) {
  case L'\0': type = Token::TK_EOF; break;
  case L',':
    next_unit();
    type = Token::TK_COMMA;
    break;
  case L'.':
    next_unit();
    type = Token::TK_PERIOD;
    break;
  case L'=':
    next_unit();
    type = Token::TK_EQUAL;
    break;
  case L'(':
    next_unit();
    type = Token::TK_OPENP;
    break;
  case L')':
    next_unit();
    type = Token::TK_CLOSEP;
    break;
  case L'[':
    next_unit();
    type = Token::TK_OPENB;
    break;
  case L']':
    next_unit();
    type = Token::TK_CLOSEB;
    break;
  case L'{':
    next_unit();
    type = Token::TK_OPENC;
    break;
  case L'}':
    next_unit();
    type = Token::TK_CLOSEC;
    break;
  case L'*':
    next_unit();
    type = Token::TK_ASTERISK;
    break;
  case L'/':
    next_unit();
    type = Token::TK_SLASH;
    break;
  case L':':
    next_unit();
    type = Token::TK_COLON;
    break;
  case L';':
    next_unit();
    type = Token::TK_SEMICOLON;
    break;
  case L'~':
    next_unit();
    type = Token::TK_TILDE;
    break;
  case L'!':
    next_unit();
    type = Token::TK_EXCLAMATION;
    break;
  case L'#':
    next_unit();
    type = Token::TK_SHARP;
    break;
  case L'|':
    next_unit();
    type = Token::TK_PIPE;
    break;
  case L'&':
    next_unit();
    type = Token::TK_AMPERSAND;
    break;
  case L'<':
    next_unit();
    type = Token::TK_LESS;
    break;
  case L'>':
    next_unit();
    type = Token::TK_GREATER;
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
      token_.type_ = Token::TK_EOF;
      return token_;
    }
    type = Token::TK_STRING;
    break;
  }

  case L'\r':
  case L'\n':

    while (ch == L'\r' || ch == L'\n') ch = next_unit();
    type = Token::TK_NEWLINE;
    break;

  case L'+':
  case L'-': {
    if (ch == L'+') {
      ch   = next_unit();
      type = Token::TK_PLUS;

    } else if (ch == L'-') {
      ch   = next_unit();
      type = Token::TK_MINUS;
    }

    if (!b_permit_sign_number_ || !(ch >= L'0' && ch <= L'9')) break;
  }

    [[fallthrough]];
  default: {
    if (ch >= L'0' && ch <= L'9') {
      while (ch >= L'0' && ch <= L'9') ch = next_unit();
      type = Token::TK_INT;
      if (ch == L'.') {
        ch = next_unit();
        while (ch >= L'0' && ch <= L'9') ch = next_unit();
        type = Token::TK_REAL;
      }

      if (ch == L'E' || ch == L'e') {
        ch = next_unit();
        while ((ch >= L'0' && ch <= L'9') || ch == L'-') ch = next_unit();
        type = Token::TK_REAL;
      }

    } else if (((ch >= L'A' && ch <= L'Z') || (ch >= L'a' && ch <= L'z')) || ch == L'_' || ch >= 0x80) {
      while (((ch >= L'A' && ch <= L'Z') || (ch >= L'a' && ch <= L'z'))
             || (ch >= L'0' && ch <= L'9')
             || ch == L'_'
             || ch >= 0x80)
        ch = next_unit();
      type = Token::TK_ID;
    } else {
      next_unit();
      type = Token::TK_UNKNOWN;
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
  if (type == Token::TK_STRING) text = engine::text::replace_all({text, L"\\\"", L"\""});

  return token_;
}

bool Scanner::has_next() { return !has_error() && current_unit() != 0 && token_.type_code() != Token::TK_EOF; }

std::wstring& Token::get_identifier() {
  if (type_ != TK_ID) { fail(L"Token::GetIdentifier: Incorrect token type"); }
  return element_;
}

std::wstring Token::get_string() {
  if (type_ != TK_STRING || element_.size() < 2) {
    fail(L"Token::GetString: Incorrect token type");
    return {};
  }
  return element_.substr(1, element_.size() - 2);
}

int Token::get_integer() {
  if (type_ != TK_INT) {
    fail(L"Token::GetInterger: Incorrect token type");
    return {};
  }
  return number<int>(element_);
}

double Token::get_real() {
  if (type_ != TK_REAL && type_ != TK_INT) {
    fail(L"Token::GetReal: Incorrect token type");
    return {};
  }
  return number<double>(element_);
}

bool Token::get_boolean() { return element_ == L"true"; }

std::string Token::get_string_a() { return text::to_codepage(get_string(), 932); }

std::string Token::get_identifier_a() { return text::to_codepage(get_identifier(), 932); }

std::string Token::get_element_a() { return text::to_codepage(element_, 932); }

void Scanner::check_type(Token& tok, Token::Type type) {
  if (tok.type_ != type) fail_scan(L"CheckType error[" + tok.element_ + L"]:");
}

void Scanner::check_identifier(Token& tok, std::wstring_view id) {
  if (tok.type_ != Token::TK_ID || tok.element_ != id) fail_scan(L"CheckID error[" + tok.element_ + L"]:");
}

int Scanner::line_index_now() const {
  return 1
       + static_cast<int>(
           std::ranges::count(std::wstring_view(source_).substr(0, static_cast<std::size_t>(pointer_ / 2 - 1)), L'\n')
       );
}

void Scanner::set_current_pointer(int pos) {
  if (pos < 2 || pos % 2 || std::cmp_greater(pos / 2 - 1, source_.size())) {
    fail_scan(L"Invalid text range");
    return;
  }
  pointer_ = pos;
}

std::wstring Scanner::get_string(int start, int end) {
  if (start < 2 || end < start || start % 2 || end % 2 || std::cmp_greater(end / 2 - 1, source_.size())) {
    fail_scan(L"Invalid text range");
    return {};
  }
  return source_.substr(static_cast<std::size_t>(start / 2 - 1), static_cast<std::size_t>((end - start) / 2));
}

bool PropertyFile::load(std::wstring const& path) {
  values_.clear();
  auto f = io::File::reader(path);
  if (!f) return false;
  auto n = f->size();
  if (!n || *n > INT_MAX) return false;
  std::vector<char> input(*n);
  return f->read_exact(0, std::as_writable_bytes(std::span(input))) && f->close() && parse(input);
}

bool PropertyFile::parse(std::span<char const> data) {
  values_.clear();
  issue_.clear();
  line_ = 1;
  Scanner scanner(data);
  while (scanner.has_next()) {
    line_       = scanner.line_index_now();
    auto& token = scanner.advance_to_next();
    if (token.type_code() != Token::TK_ID) continue;
    auto key = token.element_at_index();
    while (true) {
      auto& part = scanner.advance_to_next();
      if (scanner.has_error() || part.type_code() == Token::TK_EQUAL) break;
      key += part.element_at_index();
    }
    auto begin = scanner.get_current_pointer();
    while (scanner.has_next() && scanner.advance_to_next().type_code() != Token::TK_NEWLINE) {}
    values_[std::move(key)] = text::trim_legacy_wide(scanner.get_string(begin, scanner.get_current_pointer()));
  }
  if (!scanner.has_error()) return true;
  issue_ = scanner.error_message_text();
  values_.clear();
  return false;
}

std::wstring PropertyFile::get_string(std::wstring_view key, std::wstring const& fallback) const {
  auto it = values_.find(key);
  return it == values_.end() ? fallback : it->second;
}

int PropertyFile::get_integer(std::wstring_view key, int fallback) const {
  auto it = values_.find(key);
  return it == values_.end() ? fallback : number<int>(it->second);
}

double PropertyFile::get_real(std::wstring_view key, double fallback) const {
  auto it = values_.find(key);
  return it == values_.end() ? fallback : number<double>(it->second);
}
}  // namespace engine::utility
