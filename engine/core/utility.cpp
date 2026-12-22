module;
#include <cstddef>
#include <shlwapi.h>
#include <windows.h>
module dnc.engine.core.utility;
import std;
import dnc.engine.core.types;
import dnc.engine.assets.unicode;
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

std::wstring PathProperty::Canonicalize(std::wstring const& path) {
  wchar_t result[MAX_PATH]{};
  if (path.size() < MAX_PATH && PathCanonicalizeW(result, path.c_str())) return result;
  return vfs::canonicalize_path(path);
}

std::wstring PathProperty::GetRelativeDirectory(std::wstring const& from, std::wstring_view to) {
  wchar_t result[MAX_PATH]{};
  if (
    from.size() >= MAX_PATH
    || to.size() >= MAX_PATH
    || !PathRelativePathToW(
      result, from.c_str(), FILE_ATTRIBUTE_DIRECTORY, std::wstring(to).c_str(), FILE_ATTRIBUTE_DIRECTORY
    )
  )
    return {};
  return GetFileDirectory(result);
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
  token_.error_ = std::make_unique<std::wstring>();
  auto decoded  = text::decode_text(std::as_bytes(bytes), text::script_codepage());
  if (!decoded || decoded->text.size() > static_cast<std::size_t>(INT_MAX / 2 - 2)) {
    Fail(L"Invalid text encoding");
    return;
  }
  source_ = std::move(decoded->text);
}

Scanner::Scanner(std::wstring const& text) {
  token_.error_ = std::make_unique<std::wstring>();
  if (text.size() > static_cast<std::size_t>(INT_MAX / 2 - 2)) Fail(L"Invalid text encoding");
  else source_ = text;
}

wchar_t Scanner::currentChar() const noexcept {
  auto pos = static_cast<std::size_t>(pointer_ / 2 - 1);
  return pos < source_.size() ? source_[pos] : 0;
}

wchar_t Scanner::nextChar() {
  if (!HasNext()) {
    Fail(L"Scanner: End-of-file already reached.");
    return 0;
  }
  pointer_ += 2;
  return currentChar();
}

void Scanner::skipComment() {
  while (true) {
    int posStart = pointer_;
    skipSpace();

    wchar_t ch = currentChar();

    if (ch == L'/') {
      int tPos = pointer_;
      ch       = nextChar();
      if (ch == L'/') {
        while (ch != L'\r' && ch != L'\n' && HasNext()) ch = nextChar();
      } else if (ch == L'*') {
        while (true) {
          ch = nextChar();
          if (HasError()) return;
          if (ch == L'*') {
            ch = nextChar();
            if (ch == L'/') break;
          }
        }
        nextChar();
      } else {
        pointer_ = tPos;
      }
    }

    if (posStart == pointer_) break;
  }
}

void Scanner::skipSpace() {
  wchar_t ch = currentChar();
  while (true) {
    if (ch != L' ' && ch != L'\t') break;
    ch = nextChar();
  }
}

Token& Scanner::Next(bool materialize) {
  if (!HasNext()) {
    raiseError(L"Scanner::Next: End-of-file already reached.");
    token_.type_ = Token::TK_EOF;
    return token_;
  }

  skipComment();
  if (HasError()) {
    token_.type_ = Token::TK_EOF;
    return token_;
  }

  wchar_t ch = currentChar();

  Token::Type type     = Token::TK_UNKNOWN;
  int         posStart = pointer_;

  switch (ch) {
  case L'\0': type = Token::TK_EOF; break;
  case L',':
    nextChar();
    type = Token::TK_COMMA;
    break;
  case L'.':
    nextChar();
    type = Token::TK_PERIOD;
    break;
  case L'=':
    nextChar();
    type = Token::TK_EQUAL;
    break;
  case L'(':
    nextChar();
    type = Token::TK_OPENP;
    break;
  case L')':
    nextChar();
    type = Token::TK_CLOSEP;
    break;
  case L'[':
    nextChar();
    type = Token::TK_OPENB;
    break;
  case L']':
    nextChar();
    type = Token::TK_CLOSEB;
    break;
  case L'{':
    nextChar();
    type = Token::TK_OPENC;
    break;
  case L'}':
    nextChar();
    type = Token::TK_CLOSEC;
    break;
  case L'*':
    nextChar();
    type = Token::TK_ASTERISK;
    break;
  case L'/':
    nextChar();
    type = Token::TK_SLASH;
    break;
  case L':':
    nextChar();
    type = Token::TK_COLON;
    break;
  case L';':
    nextChar();
    type = Token::TK_SEMICOLON;
    break;
  case L'~':
    nextChar();
    type = Token::TK_TILDE;
    break;
  case L'!':
    nextChar();
    type = Token::TK_EXCLAMATION;
    break;
  case L'#':
    nextChar();
    type = Token::TK_SHARP;
    break;
  case L'|':
    nextChar();
    type = Token::TK_PIPE;
    break;
  case L'&':
    nextChar();
    type = Token::TK_AMPERSAND;
    break;
  case L'<':
    nextChar();
    type = Token::TK_LESS;
    break;
  case L'>':
    nextChar();
    type = Token::TK_GREATER;
    break;

  case L'"': {
    ch = nextChar();

    wchar_t pre = ch;
    while (ch) {
      if (ch == L'"' && pre != L'\\') break;
      pre = ch;
      ch  = nextChar();
    }
    if (ch == L'"') nextChar();
    else {
      std::wstring error = GetString(posStart, pointer_);
      std::wstring log   = L"Scanner::Next: End-of-file already reached. -> " + error;
      pointer_           = posStart;
      raiseError(log);
      token_.type_ = Token::TK_EOF;
      return token_;
    }
    type = Token::TK_STRING;
    break;
  }

  case L'\r':
  case L'\n':

    while (ch == L'\r' || ch == L'\n') ch = nextChar();
    type = Token::TK_NEWLINE;
    break;

  case L'+':
  case L'-': {
    if (ch == L'+') {
      ch   = nextChar();
      type = Token::TK_PLUS;

    } else if (ch == L'-') {
      ch   = nextChar();
      type = Token::TK_MINUS;
    }

    if (!bPermitSignNumber_ || !(ch >= L'0' && ch <= L'9')) break;
  }

    [[fallthrough]];
  default: {
    if (ch >= L'0' && ch <= L'9') {
      while (ch >= L'0' && ch <= L'9') ch = nextChar();
      type = Token::TK_INT;
      if (ch == L'.') {
        ch = nextChar();
        while (ch >= L'0' && ch <= L'9') ch = nextChar();
        type = Token::TK_REAL;
      }

      if (ch == L'E' || ch == L'e') {
        ch = nextChar();
        while ((ch >= L'0' && ch <= L'9') || ch == L'-') ch = nextChar();
        type = Token::TK_REAL;
      }

    } else if (((ch >= L'A' && ch <= L'Z') || (ch >= L'a' && ch <= L'z')) || ch == L'_' || ch >= 0x80) {
      while (((ch >= L'A' && ch <= L'Z') || (ch >= L'a' && ch <= L'z'))
             || (ch >= L'0' && ch <= L'9')
             || ch == L'_'
             || ch >= 0x80)
        ch = nextChar();
      type = Token::TK_ID;
    } else {
      nextChar();
      type = Token::TK_UNKNOWN;
    }

    break;
  }
  }

  token_.type_     = type;
  token_.posStart_ = posStart;
  token_.posEnd_   = pointer_;
  auto& text       = token_.element_;
  if (!materialize) {
    text.clear();
    return token_;
  }

  text = GetString(posStart, pointer_);
  if (type == Token::TK_STRING) text = engine::text::replace_all({text, L"\\\"", L"\""});

  return token_;
}

bool Scanner::HasNext() { return !HasError() && currentChar() != 0 && token_.GetType() != Token::TK_EOF; }

std::wstring& Token::GetIdentifier() {
  if (type_ != TK_ID) { fail(L"Token::GetIdentifier: Incorrect token type"); }
  return element_;
}

std::wstring Token::GetString() {
  if (type_ != TK_STRING || element_.size() < 2) {
    fail(L"Token::GetString: Incorrect token type");
    return {};
  }
  return element_.substr(1, element_.size() - 2);
}

int Token::GetInteger() {
  if (type_ != TK_INT) {
    fail(L"Token::GetInterger: Incorrect token type");
    return {};
  }
  return number<int>(element_);
}

double Token::GetReal() {
  if (type_ != TK_REAL && type_ != TK_INT) {
    fail(L"Token::GetReal: Incorrect token type");
    return {};
  }
  return number<double>(element_);
}

bool Token::GetBoolean() { return element_ == L"true"; }

std::string Token::GetStringA() { return text::to_codepage(GetString(), 932); }

std::string Token::GetIdentifierA() { return text::to_codepage(GetIdentifier(), 932); }

std::string Token::GetElementA() { return text::to_codepage(element_, 932); }

void Scanner::CheckType(Token& tok, Token::Type type) {
  if (tok.type_ != type) Fail(L"CheckType error[" + tok.element_ + L"]:");
}

void Scanner::CheckIdentifer(Token& tok, std::wstring_view id) {
  if (tok.type_ != Token::TK_ID || tok.element_ != id) Fail(L"CheckID error[" + tok.element_ + L"]:");
}

int Scanner::GetCurrentLine() const {
  return 1
       + static_cast<int>(
           std::ranges::count(std::wstring_view(source_).substr(0, static_cast<std::size_t>(pointer_ / 2 - 1)), L'\n')
       );
}

void Scanner::SetCurrentPointer(int pos) {
  if (pos < 2 || pos % 2 || std::cmp_greater(pos / 2 - 1, source_.size())) {
    Fail(L"Invalid text range");
    return;
  }
  pointer_ = pos;
}

std::wstring Scanner::GetString(int start, int end) {
  if (start < 2 || end < start || start % 2 || end % 2 || std::cmp_greater(end / 2 - 1, source_.size())) {
    Fail(L"Invalid text range");
    return {};
  }
  return source_.substr(static_cast<std::size_t>(start / 2 - 1), static_cast<std::size_t>((end - start) / 2));
}

bool Scanner::CompareMemory(int start, int end, char const* data) const {
  return data
      && start >= 2
      && end >= start
      && std::cmp_less_equal(end - 2, source_.size() * 2)
      && std::memcmp(
           reinterpret_cast<char const*>(source_.data()) + (start - 2), data, static_cast<std::size_t>(end - start)
         ) == 0;
}

bool PropertyFile::Load(std::wstring const& path) {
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
  while (scanner.HasNext()) {
    line_       = scanner.GetCurrentLine();
    auto& token = scanner.Next();
    if (token.GetType() != Token::TK_ID) continue;
    auto key = token.GetElement();
    while (true) {
      auto& part = scanner.Next();
      if (scanner.HasError() || part.GetType() == Token::TK_EQUAL) break;
      key += part.GetElement();
    }
    auto begin = scanner.GetCurrentPointer();
    while (scanner.HasNext() && scanner.Next().GetType() != Token::TK_NEWLINE) {}
    values_[std::move(key)] = text::trim_legacy_wide(scanner.GetString(begin, scanner.GetCurrentPointer()));
  }
  if (!scanner.HasError()) return true;
  issue_ = scanner.GetErrorMessage();
  values_.clear();
  return false;
}

std::wstring PropertyFile::GetString(std::wstring_view key, std::wstring const& fallback) const {
  auto it = values_.find(key);
  return it == values_.end() ? fallback : it->second;
}

int PropertyFile::GetInteger(std::wstring_view key, int fallback) const {
  auto it = values_.find(key);
  return it == values_.end() ? fallback : number<int>(it->second);
}

double PropertyFile::GetReal(std::wstring_view key, double fallback) const {
  auto it = values_.find(key);
  return it == values_.end() ? fallback : number<double>(it->second);
}
}  // namespace engine::utility
