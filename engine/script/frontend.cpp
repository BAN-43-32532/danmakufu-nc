module;
#include <cassert>
module dnc.engine.script.vm;
import std;
import dnc.engine.math;
import dnc.engine.unicode;
import dnc.engine.world;

namespace engine::script {
/* lexical analyzer */

enum token_kind : std::uint8_t {
  tk_end,
  tk_invalid,
  tk_word,
  tk_real,
  tk_char,
  tk_string,
  tk_open_par,
  tk_close_par,
  tk_open_bra,
  tk_close_bra,
  tk_open_cur,
  tk_close_cur,
  tk_open_abs,
  tk_close_abs,
  tk_comma,
  tk_semicolon,
  tk_tilde,
  tk_assign,
  tk_plus,
  tk_minus,
  tk_inc,
  tk_dec,
  tk_asterisk,
  tk_slash,
  tk_percent,
  tk_caret,
  tk_e,
  tk_g,
  tk_ge,
  tk_l,
  tk_le,
  tk_ne,
  tk_exclamation,
  tk_ampersand,
  tk_and_then,
  tk_vertical,
  tk_or_else,
  tk_at,
  tk_add_assign,
  tk_subtract_assign,
  tk_multiply_assign,
  tk_divide_assign,
  tk_remainder_assign,
  tk_power_assign,
  tk_range,
  tk_ALTERNATIVE,
  tk_ASCENT,
  tk_BREAK,
  tk_CASE,
  tk_DESCENT,
  tk_ELSE,
  tk_FUNCTION,
  tk_IF,
  tk_IN,
  tk_LET,
  tk_LOCAL,
  tk_LOOP,
  tk_OTHERS,
  tk_REAL,
  tk_RETURN,
  tk_SUB,
  tk_TASK,
  tk_TIMES,
  tk_WHILE,
  tk_YIELD,
};

class Parser;

constexpr auto lead_byte(unsigned char ch) noexcept -> bool {
  return (ch >= 0x81 && ch <= 0x9f) || (ch >= 0xe0 && ch <= 0xfc);
}

class Scanner {
  friend class Parser;

 public:
  token_kind   next{};
  std::wstring error_message;

  void fail(std::wstring_view message) {
    if (error_message.empty()) error_message = message;
    next = tk_end;
  }

  std::string  word;
  double       real_value{};
  char32_t     char_value{};
  std::wstring string_value;
  int          line;

  Scanner(char const* source, char const* end, SyntaxFeatures features): line(1), syntax(features), current(source) {
    endPoint = end;
    encoding = false;
    if (source != end && end - source >= 2 && source[0] == char(0xff) && source[1] == char(0xfe)) {
      encoding = true;

      current += 2;
    }
  }

  Scanner(Scanner const& source):
    next(source.next),
    word(source.word),
    line(source.line),
    syntax(source.syntax),
    encoding(source.encoding),
    current(source.current),
    endPoint(source.endPoint) {}

  void skip();
  void advance();
  void nested_token();

 private:
  SyntaxFeatures syntax;
  bool           encoding;
  char const*    current;
  char const*    endPoint;

  inline wchar_t current_char();
  inline wchar_t index_from_current_char(int index);
  inline wchar_t next_char();
};

wchar_t Scanner::current_char() { return index_from_current_char(0); }

wchar_t Scanner::index_from_current_char(int index) {
  auto const units = encoding ? 2 : 1;
  if (current == endPoint || index >= (endPoint - current) / units) return 0;
  if (units == 1) return current[index];
  std::uint16_t result;
  std::memcpy(&result, current + static_cast<std::ptrdiff_t>(index) * 2, sizeof result);
  if constexpr (std::endian::native == std::endian::big) result = std::byteswap(result);
  return static_cast<wchar_t>(result);
}

wchar_t Scanner::next_char() {
  if (current != endPoint) current += std::min<std::ptrdiff_t>(endPoint - current, encoding ? 2 : 1);
  return current_char();
}

void Scanner::skip() {
  // 空白を飛ばす
  wchar_t ch1 = current_char();
  wchar_t ch2 = index_from_current_char(1);
  while (ch1 == '\r'
         || ch1 == '\n'
         || ch1 == L'\t'
         || ch1 == L' '
         || ch1 == L'#'
         || (ch1 == L'/' && (ch2 == L'/' || ch2 == L'*'))) {
    // コメントを飛ばす
    if (ch1 == L'#' || (ch1 == L'/' && (ch2 == L'/' || ch2 == L'*'))) {
      if (ch1 == L'/' && !syntax.slash_comments) return fail(L"Slash comments disabled");
      if (ch1 == L'#' && !syntax.include_directive) {
        int i = 1;
        while (index_from_current_char(i) == L' ' || index_from_current_char(i) == L'\t') ++i;
        constexpr std::wstring_view directive = L"include";
        if (
          std::ranges::all_of(directive, [&](wchar_t c) { return index_from_current_char(i++) == c; })
          && !std::iswalnum(index_from_current_char(i))
          && index_from_current_char(i) != L'_'
        )
          return fail(L"#include disabled");
      }
      if (ch1 == L'#' || ch2 == L'/') {
        do { ch1 = next_char(); } while (ch1 && ch1 != L'\r' && ch1 != L'\n');
      } else {
        next_char();
        ch1 = next_char();
        ch2 = index_from_current_char(1);
        while (ch1 != L'*' || ch2 != L'/') {
          if (!ch1) return fail(L"Unterminated comment");
          if (ch1 == L'\n') ++line;
          ch1 = next_char();
          ch2 = index_from_current_char(1);
        }
        next_char();
        ch1 = next_char();
      }
    } else if (ch1 == L'\n') {
      ++line;
      ch1 = next_char();
    } else ch1 = next_char();
    ch2 = index_from_current_char(1);
  }
}

void Scanner::nested_token() {
  if (encoding) {
    while (endPoint - current >= 2) {
      wchar_t ch;
      std::memcpy(&ch, current, sizeof ch);
      switch (ch) {
      case 0    :
      case L'{' :
      case L'}' :
      case L'#' :
      case L'/' :
      case L'\\':
      case L'\'':
      case L'"' :
      case L'\n': return advance();
      default   : current += 2; break;
      }
    }
  }
  advance();
}

void Scanner::advance() {
  skip();
  if (!error_message.empty()) return;

  wchar_t ch = current_char();
  if (ch == L'\0' || current >= endPoint) {
    next = tk_end;
    return;
  }

  switch (ch) {
  case L'[':
    next = tk_open_bra;
    next_char();
    break;
  case L']':
    next = tk_close_bra;
    next_char();
    break;
  case L'(':
    next = tk_open_par;
    ch   = next_char();
    if (ch == L'|') {
      next = tk_open_abs;
      next_char();
    }
    break;
  case L')':
    next = tk_close_par;
    next_char();
    break;
  case L'{':
    next = tk_open_cur;
    next_char();
    break;
  case L'}':
    next = tk_close_cur;
    next_char();
    break;
  case L'@':
    next = tk_at;
    next_char();
    break;
  case L',':
    next = tk_comma;
    next_char();
    break;
  case L';':
    next = tk_semicolon;
    next_char();
    break;
  case L'~':
    next = tk_tilde;
    next_char();
    break;
  case L'*':
    next = tk_asterisk;
    ch   = next_char();
    if (ch == L'=') {
      next = tk_multiply_assign;
      next_char();
    }
    break;
  case L'/':
    next = tk_slash;
    ch   = next_char();
    if (ch == L'=') {
      next = tk_divide_assign;
      next_char();
    }
    break;
  case L'%':
    next = tk_percent;
    ch   = next_char();
    if (ch == L'=') {
      next = tk_remainder_assign;
      next_char();
    }
    break;
  case L'^':
    next = tk_caret;
    ch   = next_char();
    if (ch == L'=') {
      next = tk_power_assign;
      next_char();
    }
    break;
  case L'=':
    next = tk_assign;
    ch   = next_char();
    if (ch == L'=') {
      next = tk_e;
      next_char();
    }
    break;
  case L'>':
    next = tk_g;
    ch   = next_char();
    if (ch == L'=') {
      next = tk_ge;
      next_char();
    }
    break;
  case L'<':
    next = tk_l;
    ch   = next_char();
    if (ch == L'=') {
      next = tk_le;
      next_char();
    }
    break;
  case L'!':
    next = tk_exclamation;
    ch   = next_char();
    if (ch == L'=') {
      next = tk_ne;
      next_char();
    }
    break;
  case L'+':
    next = tk_plus;
    ch   = next_char();
    if (ch == L'+') {
      next = tk_inc;
      next_char();
    } else if (ch == L'=') {
      next = tk_add_assign;
      next_char();
    }
    break;
  case L'-':
    next = tk_minus;
    ch   = next_char();
    if (ch == L'-') {
      next = tk_dec;
      next_char();
    } else if (ch == L'=') {
      next = tk_subtract_assign;
      next_char();
    }
    break;
  case L'&':
    next = tk_ampersand;
    ch   = next_char();
    if (ch == L'&') {
      next = tk_and_then;
      next_char();
    }
    break;
  case L'|':
    next = tk_vertical;
    ch   = next_char();
    if (ch == L'|') {
      next = tk_or_else;
      next_char();
    } else if (ch == L')') {
      next = tk_close_abs;
      next_char();
    }
    break;
  case L'.':
    ch = next_char();
    if (ch == L'.') {
      next = tk_range;
      next_char();
    } else {
      std::wstring diagnostic;
      diagnostic += L"It's script does not allow to alone period\r\n";
      diagnostic += L"(単独のピリオドはこのスクリプトでは使いません)";
      return fail(diagnostic);
    }
    break;

  case L'\'':
  case L'\"': {
    wchar_t q   = current_char();
    next        = (q == L'\"') ? tk_string : tk_char;
    ch          = next_char();
    wchar_t pre = next;
    if (encoding) {
      std::wstring s;
      while (true) {
        if (!ch) return fail(L"Unterminated string literal");
        if (ch == q && pre != L'\\') break;

        if (ch == L'\\') {
          if (pre == L'\\') s += ch;
        } else {
          s += ch;
        }

        pre = ch;
        ch  = next_char();
      }
      next_char();
      string_value = s;
    } else {
      std::string s;
      while (true) {
        if (!ch) return fail(L"Unterminated string literal");
        if (ch == q && pre != L'\\') break;

        if (ch == L'\\') {
          if (pre == L'\\') s += *current;
        } else {
          s += *current;
        }

        pre = ch;

        if (lead_byte(static_cast<unsigned char>(*current))) {
          ch = next_char();
          if (!ch) return fail(L"Unterminated string literal");
          s += *current;
        }
        ch = next_char();
      }
      next_char();
      string_value = to_wide(s);
    }

    if (q == L'\'') {
      std::wstring_view rest(string_value);
      char_value = engine::text::take_point(rest);
      if (!rest.empty() || !engine::text::scalar(char_value)) return fail(L"文字型の値の長さは1だけです");
    }
  } break;
  case L'\\': {
    ch        = next_char();
    next      = tk_char;
    wchar_t c = ch;
    ch        = next_char();
    switch (c) {
    case L'0': char_value = L'\0'; break;
    case L'n': char_value = L'\n'; break;
    case L'r': char_value = L'\r'; break;
    case L't': char_value = L'\t'; break;
    case L'x':
      char_value = 0;
      while (std::isxdigit(ch)) {
        // The original condition includes the accumulator, not the selected digit.
        char_value = (char_value * 16 + (ch >= L'a')) != 0 ? ch - L'a' + 10 : (ch >= L'A') ? ch - L'A' + 10 : ch - L'0';
        ch         = next_char();
      }
      break;
    default: {
      std::wstring diagnostic;
      diagnostic += L"There is a strange character.\r\n";
      diagnostic += L"特殊文字が変です(「\"...\"」を忘れていませんか)";
      return fail(diagnostic);
    }
    }
  } break;
  default:
    if (ch >= L'0' && ch <= L'9') {
      next       = tk_real;
      real_value = 0.0;
      do {
        real_value = real_value * 10. + (ch - L'0');
        ch         = next_char();
      } while (ch >= L'0' && ch <= L'9');

      wchar_t ch2 = index_from_current_char(1);
      if (ch == L'.' && std::iswdigit(ch2)) {
        ch       = next_char();
        double d = 1;
        while (ch >= L'0' && ch <= L'9') {
          d          = d / 10;
          real_value = real_value + d * (ch - L'0');
          ch         = next_char();
        }
      }
    } else if (
      ((ch >= L'A' && ch <= L'Z') || (ch >= L'a' && ch <= L'z') || (ch >= 128 && std::iswalpha(ch))) || ch == L'_'
    ) {
      next = tk_word;
      if (encoding) {
        word = "";
        do {
          word += (char) ch;
          ch    = next_char();
        } while (((ch >= L'A' && ch <= L'Z') || (ch >= L'a' && ch <= L'z') || (ch >= 128 && std::iswalpha(ch)))
                 || ch == '_'
                 || (ch >= L'0' && ch <= L'9'));
      } else {
        auto const* pStart = current;
        do {
          ch = next_char();
        } while (((ch >= L'A' && ch <= L'Z') || (ch >= L'a' && ch <= L'z') || (ch >= 128 && std::iswalpha(ch)))
                 || ch == '_'
                 || (ch >= L'0' && ch <= L'9'));
        word.assign(pStart, current);
      }

      switch (word.size()) {
      case 2:
        if (word == "if") {
          next = tk_IF;
          break;
        }
        if (word == "in") {
          next = tk_IN;
          break;
        }
        break;
      case 3:
        if (word == "let") {
          next = tk_LET;
          break;
        }
        if (word == "sub") {
          next = tk_SUB;
          break;
        }
        if (word == "var") {
          next = tk_LET;
          break;
        }
        break;
      case 4:
        if (word == "case") {
          next = tk_CASE;
          break;
        }
        if (word == "else") {
          next = tk_ELSE;
          break;
        }
        if (word == "loop") {
          next = tk_LOOP;
          break;
        }
        if (word == "real") {
          next = tk_REAL;
          break;
        }
        if (word == "task") {
          next = tk_TASK;
          break;
        }
        break;
      case 5:
        if (word == "break") {
          next = tk_BREAK;
          break;
        }
        if (word == "local") {
          next = tk_LOCAL;
          break;
        }
        if (word == "times") {
          next = tk_TIMES;
          break;
        }
        if (word == "while") {
          next = tk_WHILE;
          break;
        }
        if (word == "yield") {
          next = tk_YIELD;
          break;
        }
        break;
      case 6:
        if (word == "ascent") {
          next = tk_ASCENT;
          break;
        }
        if (word == "others") {
          next = tk_OTHERS;
          break;
        }
        if (word == "return") {
          next = tk_RETURN;
          break;
        }
        break;
      case 7:
        if (word == "descent") {
          next = tk_DESCENT;
          break;
        }
        break;
      case 8:
        if (word == "function") {
          next = tk_FUNCTION;
          break;
        }
        break;
      case 11:
        if (word == "alternative") {
          next = tk_ALTERNATIVE;
          break;
        }
        break;
      default: break;
      }
    } else {
      next = tk_invalid;
    }
  }
}

/* parser */

class Parser {
 public:
  struct symbol {
    int                    level;
    CompiledScript::block* sub;
    int                    variable;
  };

  struct scope: public std::unordered_map<std::string, symbol> {
    CompiledScript::block_kind kind;

    scope(CompiledScript::block_kind the_kind): kind(the_kind) {}
  };

  std::vector<scope> frame;
  Scanner*           lex;

  struct Cursor {
    char const* position;
    int         line;
  };

  std::unordered_map<char const*, Cursor> closing_braces;
  CompiledScript*                         engine;
  bool                                    error;
  std::wstring                            error_message;
  int                                     error_line{};

  void fail(std::wstring_view message, int line) {
    if (error) return;
    error         = true;
    error_line    = line;
    error_message = message;
    lex->next     = tk_end;
  }

  bool advance() {
    lex->advance();
    return !failed(*lex);
  }

  bool failed(Scanner const& cursor) {
    if (!cursor.error_message.empty()) fail(cursor.error_message, cursor.line);
    return error;
  }

  std::map<std::string, CompiledScript::block*, std::less<>> events;

  Parser(CompiledScript* e, Scanner* s, int funcc, NativeFunction const* funcv, bool cached);

  ~Parser() = default;

  void parse_parentheses(CompiledScript::block* block);
  void parse_clause(CompiledScript::block* block);
  void parse_prefix(CompiledScript::block* block);
  void parse_suffix(CompiledScript::block* block);
  void parse_product(CompiledScript::block* block);
  void parse_sum(CompiledScript::block* block);
  void parse_comparison(CompiledScript::block* block);
  void parse_logic(CompiledScript::block* block);
  void parse_expression(CompiledScript::block* block);
  int  parse_arguments(CompiledScript::block* block);
  void parse_statements(CompiledScript::block* block);
  void parse_inline_block(CompiledScript::block* block, CompiledScript::block_kind kind);
  void parse_block(CompiledScript::block* block, std::vector<std::string> const* args, bool adding_result);

 private:
  void    register_function(NativeFunction const& func, bool external, bool cached);
  symbol* search(std::string const& name);
  symbol* search_result();
  void    scan_current_scope(int level, std::vector<std::string> const* args, bool adding_result);
  void    write_operation(CompiledScript::block* block, char const* name, int clauses);

  typedef CompiledScript::code code;
};

Parser::Parser(CompiledScript* e, Scanner* s, int funcc, NativeFunction const* funcv, bool cached):
  lex(s), engine(e), error(false) {
  frame.emplace_back(CompiledScript::bk_normal);
  if (!cached) frame.front().reserve(funcc + builtins().size());

  for (auto const& op: builtins()) register_function(op, false, cached);
  for (int i = 0; i < funcc; ++i) register_function(funcv[i], true, cached);
  if (cached) return;

  if (!advance()) return;

  scan_current_scope(0, nullptr, false);
  if (error) return;
  parse_statements(engine->main_block);
  if (error) return;
  if (lex->next != tk_end) {
    std::wstring diagnostic;
    diagnostic += L"Unable to be interpreted (Don't forget \";\"s).\r\n";
    diagnostic += L"(解釈できないものがあります(「;」を忘れていませんか))";
    fail(diagnostic, lex->line);
  }
}

void Parser::register_function(NativeFunction const& func, bool external, bool cached) {
  symbol s;
  s.level          = 0;
  s.sub            = engine->new_block(0, CompiledScript::bk_function);
  s.sub->arguments = static_cast<int>(func.arguments);
  if (!cached || engine->hooks_.observer.detail()) s.sub->name = func.name;
  s.sub->func            = func.func;
  s.sub->externalBinding = external;
  s.sub->numeric         = func.numeric;
  s.sub->leaf            = func.leaf;
  if (external) s.sub->effects = func.effects;
  s.sub->return_kind = func.return_kind;
  s.sub->direct      = func.direct;
  s.sub->literal     = func.literal;
  s.sub->number      = func.number;
  s.variable         = -1;
  if (!cached) frame[0][s.sub->name] = s;
}

Parser::symbol* Parser::search(std::string const& name) {
  for (int i = static_cast<int>(frame.size()) - 1; i >= 0; --i) {
    if (auto it = frame[i].find(name); it != frame[i].end()) return &it->second;
  }
  return nullptr;
}

Parser::symbol* Parser::search_result() {
  for (int i = static_cast<int>(frame.size()) - 1; i >= 0; --i) {
    if (frame[i].find("result") != frame[i].end()) return &(frame[i]["result"]);
    if (frame[i].kind == CompiledScript::bk_sub || frame[i].kind == CompiledScript::bk_microthread) return nullptr;
  }
  return nullptr;
}

void Parser::scan_current_scope(int level, std::vector<std::string> const* args, bool adding_result) {
  // 先読みして識別子を登録する
  Scanner                  lex2(*lex);
  std::vector<char const*> openings;
  scope*                   current_frame = &frame[frame.size() - 1];
  int                      cur           = 0;
  int                      var           = 0;

  if (adding_result) {
    symbol s;
    s.level    = level;
    s.sub      = nullptr;
    s.variable = var;
    ++var;
    (*current_frame)["result"] = s;
  }

  if (args != nullptr) {
    for (unsigned i = 0; i < args->size(); ++i) {
      symbol s;
      s.level    = level;
      s.sub      = nullptr;
      s.variable = var;
      ++var;
      (*current_frame)[(*args)[i]] = s;
    }
  }

  while (cur >= 0 && lex2.next != tk_end && lex2.next != tk_invalid) {
    // The parent needs only the boundaries of nested scopes. Their
    // declarations are scanned when the parser actually enters them.
    if (cur && lex2.next != tk_open_cur && lex2.next != tk_close_cur) {
      lex2.nested_token();
      if (failed(lex2)) return;
      continue;
    }
    switch (lex2.next) {
    case tk_open_cur:
      if (auto end = closing_braces.find(lex2.current); end != closing_braces.end()) {
        lex2.current = end->second.position;
        lex2.line    = end->second.line;
        lex2.advance();
        if (failed(lex2)) return;
        break;
      }
      openings.push_back(lex2.current);
      ++cur;
      lex2.nested_token();
      if (failed(lex2)) return;
      break;
    case tk_close_cur:
      if (!openings.empty()) {
        closing_braces.emplace(openings.back(), Cursor{lex2.current, lex2.line});
        openings.pop_back();
      }
      --cur;
      if (cur > 0) lex2.nested_token();
      else lex2.advance();
      if (failed(lex2)) return;
      break;
    case tk_at      :
    case tk_SUB     :
    case tk_FUNCTION:
    case tk_TASK    : {
      token_kind type = lex2.next;
      lex2.advance();
      if (failed(lex2)) return;
      if (cur == 0) {
        if ((*current_frame).find(lex2.word) != (*current_frame).end()) {
          std::wstring diagnostic;
          diagnostic += L"Functions and variables of the same name are declared in the same scope.\r\n";
          diagnostic += L"(同じスコープで同名のルーチンが複数宣言されています)";
          return fail(diagnostic, lex2.line);
        }
        CompiledScript::block_kind kind = (type == tk_SUB || type == tk_at) ? CompiledScript::bk_sub
                                        : (type == tk_FUNCTION)             ? CompiledScript::bk_function
                                                                            : CompiledScript::bk_microthread;

        symbol s;
        s.level                     = level;
        s.sub                       = engine->new_block(level + 1, kind);
        s.sub->name                 = lex2.word;
        s.sub->func                 = nullptr;
        s.variable                  = -1;
        (*current_frame)[lex2.word] = s;
        lex2.advance();
        if (failed(lex2)) return;
        if (kind != CompiledScript::bk_sub && lex2.next == tk_open_par) {
          lex2.advance();
          if (failed(lex2)) return;
          while (lex2.next == tk_word || lex2.next == tk_LET || lex2.next == tk_REAL) {
            ++(s.sub->arguments);
            if (lex2.next == tk_LET || lex2.next == tk_REAL) {
              lex2.advance();
              if (failed(lex2)) return;
            }
            if (lex2.next == tk_word) {
              lex2.advance();
              if (failed(lex2)) return;
            }
            if (lex2.next != tk_comma) break;
            lex2.advance();
            if (failed(lex2)) return;
          }
        }
      }
    } break;
    case tk_REAL:
    case tk_LET:
      lex2.advance();
      if (failed(lex2)) return;
      if (cur == 0) {
        if ((*current_frame).find(lex2.word) != (*current_frame).end()) {
          std::wstring diagnostic;
          diagnostic += L"Variables of the same name are declared in the same scope.\r\n";
          diagnostic += L"(同じスコープで同名の変数が複数宣言されています)";
          return fail(diagnostic, lex2.line);
        }
        symbol s;
        s.level    = level;
        s.sub      = nullptr;
        s.variable = var;
        ++var;
        (*current_frame)[lex2.word] = s;

        lex2.advance();
        if (failed(lex2)) return;
      }
      break;
    default:
      lex2.advance();
      if (failed(lex2)) return;
      break;
    }
  }
}

void Parser::write_operation(CompiledScript::block* block, char const* name, int clauses) {
  symbol* s = search(name);
  assert(s != nullptr);
  if (s->sub->arguments != clauses) {
    std::wstring diagnostic;
    diagnostic += L"Overwriting function does not allow to different argument count.\r\n";
    diagnostic += L"(演算子に対応する関数が上書き定義されましたが引数の数が違います)";
    return fail(diagnostic, lex->line);
  }

  block->codes.push_back(CompiledScript::code(lex->line, CompiledScript::pc_call_and_push_result, s->sub, clauses));
}

void Parser::parse_parentheses(CompiledScript::block* block) {
  if (lex->next != tk_open_par) {
    std::wstring diagnostic;
    diagnostic += L"\"(\" is nessasary.\r\n";
    diagnostic += L"(\"(\"が必要です)";
    return fail(diagnostic, lex->line);
  }
  if (!advance()) return;

  parse_expression(block);
  if (error) return;

  if (lex->next != tk_close_par) {
    std::wstring diagnostic;
    diagnostic += L"\")\" is nessasary.\r\n";
    diagnostic += L"(\")\"が必要です)";
    return fail(diagnostic, lex->line);
  }
  if (!advance()) return;
}

void Parser::parse_clause(CompiledScript::block* block) {
  if (lex->next == tk_real) {
    block->codes.push_back(
      code(lex->line, CompiledScript::pc_push_value, ScriptValue(engine->get_real_type(), lex->real_value))
    );
    if (!advance()) return;
  } else if (lex->next == tk_char) {
    block->codes.push_back(
      code(lex->line, CompiledScript::pc_push_value, ScriptValue(engine->get_char_type(), lex->char_value))
    );
    if (!advance()) return;
  } else if (lex->next == tk_string) {
    std::wstring str = lex->string_value;
    if (!advance()) return;
    while (lex->next == tk_string || lex->next == tk_char) {
      if (lex->next == tk_string) str += lex->string_value;
      else engine::text::append_point(str, lex->char_value);
      if (!advance()) return;
    }
    block->codes.push_back(code(lex->line, CompiledScript::pc_push_value, ScriptValue(engine->get_string_type(), str)));
  } else if (lex->next == tk_word) {
    symbol* s = search(lex->word);
    if (s == nullptr) {
      std::wstring diagnostic;
      diagnostic += to_wide(lex->word) + L" is not defined.\r\n";
      diagnostic += L"(" + to_wide(lex->word) + L"は未定義の識別子です)";
      return fail(diagnostic, lex->line);
    }

    if (!advance()) return;

    if (s->sub != nullptr) {
      if (s->sub->kind != CompiledScript::bk_function) {
        std::wstring diagnostic;
        diagnostic += L"sub and task cannot call in the statement.\r\n";
        diagnostic += L"(subやtaskは式中で呼べません)";
        return fail(diagnostic, lex->line);
      }

      int argc = parse_arguments(block);
      if (error) return;

      if (argc != s->sub->arguments) {
        std::wstring diagnostic;
        diagnostic +=
          to_wide(s->sub->name)
          + L" incorrect number of parameters. Check to make sure you have the correct number of parameters.\r\n";
        diagnostic += L"(" + to_wide(s->sub->name) + L"の引数の数が違います)";
        return fail(diagnostic, lex->line);
      }

      block->codes.push_back(code(lex->line, CompiledScript::pc_call_and_push_result, s->sub, argc));
    } else {
      // 変数
      block->codes.push_back(code(lex->line, CompiledScript::pc_push_variable, s->level, s->variable));
    }
  } else if (lex->next == tk_open_bra) {
    if (!advance()) return;
    block->codes.push_back(
      code(lex->line, CompiledScript::pc_push_value, ScriptValue(engine->get_string_type(), std::wstring()))
    );
    while (lex->next != tk_close_bra) {
      parse_expression(block);
      if (error) return;
      write_operation(block, "append", 2);
      if (error) return;
      if (lex->next != tk_comma) break;
      if (!advance()) return;
    }
    if (lex->next != tk_close_bra) {
      std::wstring diagnostic;
      diagnostic += L"\"]\" is nessasary.\r\n";
      diagnostic += L"(\"]\"が必要です)";
      return fail(diagnostic, lex->line);
    }
    if (!advance()) return;
  } else if (lex->next == tk_open_abs) {
    if (!advance()) return;
    parse_expression(block);
    if (error) return;
    write_operation(block, "absolute", 1);
    if (error) return;
    if (lex->next != tk_close_abs) {
      std::wstring diagnostic;
      diagnostic += L"\"|\" is nessasary.\r\n";
      diagnostic += L"(\"|)\"が必要です)";
      return fail(diagnostic, lex->line);
    }
    if (!advance()) return;
  } else if (lex->next == tk_open_par) {
    parse_parentheses(block);
    if (error) return;
  } else {
    std::wstring diagnostic;
    diagnostic += L"Invalid expression.\r\n";
    diagnostic += L"(項として無効な式があります)";
    return fail(diagnostic, lex->line);
  }
}

void Parser::parse_suffix(CompiledScript::block* block) {
  parse_clause(block);
  if (error) return;
  if (lex->next == tk_caret) {
    if (!advance()) return;
    parse_suffix(block);  // 再帰
    if (error) return;
    write_operation(block, "power", 2);
    if (error) return;
  } else {
    while (lex->next == tk_open_bra) {
      if (!advance()) return;
      parse_expression(block);
      if (error) return;

      if (lex->next == tk_range) {
        if (!advance()) return;
        parse_expression(block);
        if (error) return;
        write_operation(block, "slice", 3);
        if (error) return;
      } else {
        write_operation(block, "index_", 2);
        if (error) return;
      }

      if (lex->next != tk_close_bra) {
        std::wstring diagnostic;
        diagnostic += L"\"]\" is nessasary.\r\n";
        diagnostic += L"(\"]\"が必要です)";
        return fail(diagnostic, lex->line);
      }
      if (!advance()) return;
    }
  }
}

void Parser::parse_prefix(CompiledScript::block* block) {
  if (lex->next == tk_plus) {
    if (!advance()) return;
    parse_prefix(block);  // 再帰
    if (error) return;
  } else if (lex->next == tk_minus) {
    if (!advance()) return;
    parse_prefix(block);  // 再帰
    if (error) return;
    write_operation(block, "negative", 1);
    if (error) return;
  } else if (lex->next == tk_exclamation) {
    if (!advance()) return;
    parse_prefix(block);  // 再帰
    if (error) return;
    write_operation(block, "not", 1);
    if (error) return;
  } else {
    parse_suffix(block);
    if (error) return;
  }
}

void Parser::parse_product(CompiledScript::block* block) {
  parse_prefix(block);
  if (error) return;
  while (lex->next == tk_asterisk || lex->next == tk_slash || lex->next == tk_percent) {
    char const* name = (lex->next == tk_asterisk) ? "multiply" : (lex->next == tk_slash) ? "divide" : "remainder";
    if (!advance()) return;
    parse_prefix(block);
    if (error) return;
    write_operation(block, name, 2);
    if (error) return;
  }
}

void Parser::parse_sum(CompiledScript::block* block) {
  parse_product(block);
  if (error) return;
  while (lex->next == tk_tilde || lex->next == tk_plus || lex->next == tk_minus) {
    char const* name = (lex->next == tk_tilde) ? "concatenate" : (lex->next == tk_plus) ? "add" : "subtract";
    if (!advance()) return;
    parse_product(block);
    if (error) return;
    write_operation(block, name, 2);
    if (error) return;
  }
}

void Parser::parse_comparison(CompiledScript::block* block) {
  parse_sum(block);
  if (error) return;
  switch (lex->next) {
  case tk_assign: {
    std::wstring diagnostic;
    diagnostic += L"Do you not mistake it for \"==\"?\r\n";
    diagnostic += L"(\"==\"と間違えてませんか？)";
    return fail(diagnostic, lex->line);
  }

  case tk_e :
  case tk_g :
  case tk_ge:
  case tk_l :
  case tk_le:
  case tk_ne: {
    token_kind op = lex->next;
    if (!advance()) return;
    parse_sum(block);
    if (error) return;
    write_operation(block, "compare", 2);
    if (error) return;
    switch (op) {
    case tk_e : block->codes.push_back(code(lex->line, CompiledScript::pc_compare_e)); break;
    case tk_g : block->codes.push_back(code(lex->line, CompiledScript::pc_compare_g)); break;
    case tk_ge: block->codes.push_back(code(lex->line, CompiledScript::pc_compare_ge)); break;
    case tk_l : block->codes.push_back(code(lex->line, CompiledScript::pc_compare_l)); break;
    case tk_le: block->codes.push_back(code(lex->line, CompiledScript::pc_compare_le)); break;
    case tk_ne: block->codes.push_back(code(lex->line, CompiledScript::pc_compare_ne)); break;
    default   : std::unreachable();
    }
    break;
  }
  default: break;
  }
}

void Parser::parse_logic(CompiledScript::block* block) {
  parse_comparison(block);
  if (error) return;
  while (lex->next == tk_and_then || lex->next == tk_or_else) {
    CompiledScript::command_kind cmd =
      (lex->next == tk_and_then) ? CompiledScript::pc_case_if_not : CompiledScript::pc_case_if;
    if (!advance()) return;

    block->codes.push_back(code(lex->line, CompiledScript::pc_dup));
    block->codes.push_back(code(lex->line, CompiledScript::pc_case_begin));
    block->codes.push_back(code(lex->line, cmd));
    block->codes.push_back(code(lex->line, CompiledScript::pc_pop));

    parse_comparison(block);
    if (error) return;

    block->codes.push_back(code(lex->line, CompiledScript::pc_case_end));
  }
}

void Parser::parse_expression(CompiledScript::block* block) {
  parse_logic(block);
  if (error) return;
}

int Parser::parse_arguments(CompiledScript::block* block) {
  int result = 0;
  if (lex->next == tk_open_par) {
    if (!advance()) return 0;
    while (lex->next != tk_close_par) {
      ++result;
      parse_expression(block);
      if (error) return 0;
      if (lex->next != tk_comma) break;
      if (!advance()) return 0;
    }
    if (lex->next != tk_close_par) {
      std::wstring diagnostic;
      diagnostic += L"\")\" is nessasary.\r\n";
      diagnostic += L"(\")\"が必要です)";
      fail(diagnostic, lex->line);
      return 0;
    }
    if (!advance()) return 0;
  }
  return result;
}

void Parser::parse_statements(CompiledScript::block* block) {
  while (true) {
    bool need_semicolon = true;

    if (lex->next == tk_word) {
      symbol* s = search(lex->word);
      if (s == nullptr) {
        std::wstring diagnostic;
        diagnostic += to_wide(lex->word) + L" is not defined.\r\n";
        diagnostic += L"(" + to_wide(lex->word) + L"は未定義の識別子です)";
        return fail(diagnostic, lex->line);
      }
      if (!advance()) return;
      switch (lex->next) {
      case tk_assign:
        if (!advance()) return;
        parse_expression(block);
        if (error) return;
        block->codes.push_back(code(lex->line, CompiledScript::pc_assign, s->level, s->variable));
        break;

      case tk_open_bra:
        block->codes.push_back(code(lex->line, CompiledScript::pc_push_variable_writable, s->level, s->variable));
        if (!advance()) return;
        parse_expression(block);
        if (error) return;
        if (lex->next != tk_close_bra) {
          std::wstring diagnostic;
          diagnostic += L"\"]\" is nessasary.\r\n";
          diagnostic += L"(\"]\"が必要です)";
          return fail(diagnostic, lex->line);
        }
        if (!advance()) return;
        block->codes.push_back(code(lex->line, CompiledScript::pc_check_index));
        if (lex->next != tk_assign) {
          std::wstring diagnostic;
          diagnostic += L"\"=\" is nessasary.\r\n";
          diagnostic += L"(\"=\"が必要です)";
          return fail(diagnostic, lex->line);
        }
        if (!advance()) return;
        parse_expression(block);
        if (error) return;
        block->codes.push_back(code(lex->line, CompiledScript::pc_assign_writable, s->level, s->variable));
        break;

      case tk_add_assign      :
      case tk_subtract_assign :
      case tk_multiply_assign :
      case tk_divide_assign   :
      case tk_remainder_assign:
      case tk_power_assign    : {
        char const* f;
        switch (lex->next) {
        case tk_add_assign      : f = "add"; break;
        case tk_subtract_assign : f = "subtract"; break;
        case tk_multiply_assign : f = "multiply"; break;
        case tk_divide_assign   : f = "divide"; break;
        case tk_remainder_assign: f = "remainder"; break;
        case tk_power_assign    : f = "power"; break;
        default                 : std::unreachable();
        }
        if (!advance()) return;

        block->codes.push_back(code(lex->line, CompiledScript::pc_push_variable, s->level, s->variable));

        parse_expression(block);
        if (error) return;
        write_operation(block, f, 2);
        if (error) return;

        block->codes.push_back(code(lex->line, CompiledScript::pc_assign, s->level, s->variable));
      } break;

      case tk_inc:
      case tk_dec: {
        char const* f = (lex->next == tk_inc) ? "successor" : "predecessor";
        if (!advance()) return;

        block->codes.push_back(code(lex->line, CompiledScript::pc_push_variable, s->level, s->variable));
        write_operation(block, f, 1);
        if (error) return;
        block->codes.push_back(code(lex->line, CompiledScript::pc_assign, s->level, s->variable));
      } break;
      default:
        // 関数, sub呼出し
        if (s->sub == nullptr) {
          std::wstring diagnostic;
          diagnostic += L"You cannot call a variable as if it were a function or a subroutine.\r\n";
          diagnostic += L"(変数は関数やsubのようには呼べません)";
          return fail(diagnostic, lex->line);
        }

        int argc = parse_arguments(block);
        if (error) return;

        if (argc != s->sub->arguments) {
          std::wstring diagnostic;
          diagnostic +=
            to_wide(s->sub->name)
            + L" incorrect number of parameters. Check to make sure you have the correct number of parameters.\r\n";
          diagnostic += L"(" + to_wide(s->sub->name) + L"の引数の数が違います)";
          return fail(diagnostic, lex->line);
        }

        block->codes.push_back(code(lex->line, CompiledScript::pc_call, s->sub, argc));
      }
    } else if (lex->next == tk_LET || lex->next == tk_REAL) {
      if (!advance()) return;

      if (lex->next != tk_word) {
        std::wstring diagnostic;
        diagnostic += L"Symbol name is nessasary.\r\n";
        diagnostic += L"(識別子が必要です)";
        return fail(diagnostic, lex->line);
      }

      symbol* s = search(lex->word);

      if (!advance()) return;
      if (lex->next == tk_assign) {
        if (!advance()) return;
        parse_expression(block);
        if (error) return;
        block->codes.push_back(code(lex->line, CompiledScript::pc_assign, s->level, s->variable));
      }
    } else if (lex->next == tk_LOCAL) {
      if (!advance()) return;
      parse_inline_block(block, CompiledScript::bk_normal);
      if (error) return;
      need_semicolon = false;
    } else if (lex->next == tk_LOOP) {
      if (!advance()) return;
      if (lex->next == tk_open_par) {
        parse_parentheses(block);
        if (error) return;
        int ip = static_cast<int>(block->codes.size());
        block->codes.push_back(code(lex->line, CompiledScript::pc_loop_count));
        parse_inline_block(block, CompiledScript::bk_loop);
        if (error) return;
        block->codes.push_back(code(lex->line, CompiledScript::pc_loop_back, ip));
        block->codes.push_back(code(lex->line, CompiledScript::pc_pop));
      } else {
        int ip = static_cast<int>(block->codes.size());
        parse_inline_block(block, CompiledScript::bk_loop);
        if (error) return;
        block->codes.push_back(code(lex->line, CompiledScript::pc_loop_back, ip));
      }
      need_semicolon = false;
    } else if (lex->next == tk_TIMES) {
      if (!advance()) return;
      parse_parentheses(block);
      if (error) return;
      int ip = static_cast<int>(block->codes.size());
      if (lex->next == tk_LOOP) {
        if (!advance()) return;
      }
      block->codes.push_back(code(lex->line, CompiledScript::pc_loop_count));
      parse_inline_block(block, CompiledScript::bk_loop);
      if (error) return;
      block->codes.push_back(code(lex->line, CompiledScript::pc_loop_back, ip));
      block->codes.push_back(code(lex->line, CompiledScript::pc_pop));
      need_semicolon = false;
    } else if (lex->next == tk_WHILE) {
      if (!advance()) return;
      int ip = static_cast<int>(block->codes.size());
      parse_parentheses(block);
      if (error) return;
      if (lex->next == tk_LOOP) {
        if (!advance()) return;
      }
      block->codes.push_back(code(lex->line, CompiledScript::pc_loop_if));
      parse_inline_block(block, CompiledScript::bk_loop);
      if (error) return;
      block->codes.push_back(code(lex->line, CompiledScript::pc_loop_back, ip));
      need_semicolon = false;
    } else if (lex->next == tk_ASCENT || lex->next == tk_DESCENT) {
      bool back = lex->next == tk_DESCENT;
      if (!advance()) return;

      if (lex->next != tk_open_par) {
        std::wstring diagnostic;
        diagnostic += L"\"(\" is nessasary.\r\n";
        diagnostic += L"(\"(\"が必要です)";
        return fail(diagnostic, lex->line);
      }
      if (!advance()) return;

      if (lex->next == tk_LET || lex->next == tk_REAL) {
        if (!advance()) return;
      }

      if (lex->next != tk_word) {
        std::wstring diagnostic;
        diagnostic += L"The symbol name is nessasary.\r\n";
        diagnostic += L"(識別子が必要です)";
        return fail(diagnostic, lex->line);
      }

      std::string s = lex->word;

      if (!advance()) return;

      if (lex->next != tk_IN) {
        std::wstring diagnostic;
        diagnostic += L"\"in\" is nessasary.\r\n";
        diagnostic += L"(inが必要です)";
        return fail(diagnostic, lex->line);
      }
      if (!advance()) return;

      parse_expression(block);
      if (error) return;

      if (lex->next != tk_range) {
        std::wstring diagnostic;
        diagnostic += L"\"..\" is nessasary.\r\n";
        diagnostic += L"(\"..\"が必要です)";
        return fail(diagnostic, lex->line);
      }
      if (!advance()) return;

      parse_expression(block);
      if (error) return;

      if (lex->next != tk_close_par) {
        std::wstring diagnostic;
        diagnostic += L"\")\" is nessasary.\r\n";
        diagnostic += L"(\")\"が必要です)";
        return fail(diagnostic, lex->line);
      }
      if (!advance()) return;

      if (lex->next == tk_LOOP) {
        if (!advance()) return;
      }

      if (!back) { block->codes.push_back(code(lex->line, CompiledScript::pc_swap)); }

      int ip = static_cast<int>(block->codes.size());

      block->codes.push_back(code(lex->line, CompiledScript::pc_dup2));
      write_operation(block, "compare", 2);
      if (error) return;

      block->codes.push_back(code(lex->line, back ? CompiledScript::pc_loop_descent : CompiledScript::pc_loop_ascent));

      if (back) {
        write_operation(block, "predecessor", 1);
        if (error) return;
      }

      CompiledScript::block*   b = engine->new_block(static_cast<int>(block->level) + 1, CompiledScript::bk_loop);
      std::vector<std::string> counter;
      counter.push_back(s);
      parse_block(b, &counter, false);
      if (error) return;
      block->codes.push_back(code(lex->line, CompiledScript::pc_dup));
      block->codes.push_back(code(lex->line, CompiledScript::pc_call, b, 1));

      if (!back) {
        write_operation(block, "successor", 1);
        if (error) return;
      }

      block->codes.push_back(code(lex->line, CompiledScript::pc_loop_back, ip));
      block->codes.push_back(code(lex->line, CompiledScript::pc_pop));
      block->codes.push_back(code(lex->line, CompiledScript::pc_pop));

      need_semicolon = false;
    } else if (lex->next == tk_IF) {
      if (!advance()) return;
      block->codes.push_back(code(lex->line, CompiledScript::pc_case_begin));

      parse_parentheses(block);
      if (error) return;
      block->codes.push_back(code(lex->line, CompiledScript::pc_case_if_not));
      parse_inline_block(block, CompiledScript::bk_normal);
      if (error) return;
      while (lex->next == tk_ELSE) {
        if (!advance()) return;
        block->codes.push_back(code(lex->line, CompiledScript::pc_case_next));
        if (lex->next == tk_IF) {
          if (!advance()) return;
          parse_parentheses(block);
          if (error) return;
          block->codes.push_back(code(lex->line, CompiledScript::pc_case_if_not));
          parse_inline_block(block, CompiledScript::bk_normal);
          if (error) return;
        } else {
          parse_inline_block(block, CompiledScript::bk_normal);
          if (error) return;
          break;
        }
      }

      block->codes.push_back(code(lex->line, CompiledScript::pc_case_end));
      need_semicolon = false;
    } else if (lex->next == tk_ALTERNATIVE) {
      if (!advance()) return;
      parse_parentheses(block);
      if (error) return;
      block->codes.push_back(code(lex->line, CompiledScript::pc_case_begin));
      while (lex->next == tk_CASE) {
        if (!advance()) return;

        if (lex->next != tk_open_par) {
          std::wstring diagnostic;
          diagnostic += L"\"(\" is nessasary.\r\n";
          diagnostic += L"(\"(\"が必要です)";
          return fail(diagnostic, lex->line);
        }
        block->codes.push_back(code(lex->line, CompiledScript::pc_case_begin));
        do {
          if (!advance()) return;

          block->codes.push_back(code(lex->line, CompiledScript::pc_dup));
          parse_expression(block);
          if (error) return;
          write_operation(block, "compare", 2);
          if (error) return;
          block->codes.push_back(code(lex->line, CompiledScript::pc_compare_e));
          block->codes.push_back(code(lex->line, CompiledScript::pc_dup));
          block->codes.push_back(code(lex->line, CompiledScript::pc_case_if));
          block->codes.push_back(code(lex->line, CompiledScript::pc_pop));

        } while (lex->next == tk_comma);
        block->codes.push_back(
          code(lex->line, CompiledScript::pc_push_value, ScriptValue(engine->get_boolean_type(), false))
        );
        block->codes.push_back(code(lex->line, CompiledScript::pc_case_end));
        if (lex->next != tk_close_par) {
          std::wstring diagnostic;
          diagnostic += L"\")\" is nessasary.\r\n";
          diagnostic += L"(\")\"が必要です)";
          return fail(diagnostic, lex->line);
        }
        if (!advance()) return;

        block->codes.push_back(code(lex->line, CompiledScript::pc_case_if_not));
        block->codes.push_back(code(lex->line, CompiledScript::pc_pop));
        parse_inline_block(block, CompiledScript::bk_normal);
        if (error) return;
        block->codes.push_back(code(lex->line, CompiledScript::pc_case_next));
      }
      if (lex->next == tk_OTHERS) {
        if (!advance()) return;
        block->codes.push_back(code(lex->line, CompiledScript::pc_pop));
        parse_inline_block(block, CompiledScript::bk_normal);
        if (error) return;
      } else {
        block->codes.push_back(code(lex->line, CompiledScript::pc_pop));
      }
      block->codes.push_back(code(lex->line, CompiledScript::pc_case_end));
      need_semicolon = false;
    } else if (lex->next == tk_BREAK) {
      if (!advance()) return;
      block->codes.push_back(code(lex->line, CompiledScript::pc_break_loop));
    } else if (lex->next == tk_RETURN) {
      if (!advance()) return;
      switch (lex->next) {
      case tk_end      :
      case tk_invalid  :
      case tk_semicolon:
      case tk_close_cur: break;
      default:
        parse_expression(block);
        if (error) return;
        symbol* s = search_result();
        if (s == nullptr) {
          std::wstring diagnostic;
          diagnostic += L"\"return\" can call in function only.\r\n";
          diagnostic += L"(ここはfunctionの中ではありません)";
          return fail(diagnostic, lex->line);
        }

        block->codes.push_back(code(lex->line, CompiledScript::pc_assign, s->level, s->variable));
      }
      block->codes.push_back(code(lex->line, CompiledScript::pc_break_routine));
    } else if (lex->next == tk_YIELD) {
      if (!advance()) return;
      block->codes.push_back(code(lex->line, CompiledScript::pc_yield));
    } else if (lex->next == tk_at || lex->next == tk_SUB || lex->next == tk_FUNCTION || lex->next == tk_TASK) {
      bool is_event = lex->next == tk_at;

      if (!advance()) return;
      if (lex->next != tk_word) {
        std::wstring diagnostic;
        diagnostic += L"Symbol name is nessasary.\r\n";
        diagnostic += L"(識別子が必要です)";
        return fail(diagnostic, lex->line);
      }

      symbol* s = search(lex->word);

      if (is_event) {
        if (s->sub->level > 1) {
          std::wstring diagnostic;
          diagnostic += L"\"@\" cannot use in inner function and task.\r\n";
          diagnostic += L"(イベントを深い階層に記述することはできません)";
          return fail(diagnostic, lex->line);
        }
        events[s->sub->name] = s->sub;
      }

      if (!advance()) return;

      std::vector<std::string> args;
      if (s->sub->kind != CompiledScript::bk_sub) {
        if (lex->next == tk_open_par) {
          if (!advance()) return;
          while (lex->next == tk_word || lex->next == tk_LET || lex->next == tk_REAL) {
            if (lex->next == tk_LET || lex->next == tk_REAL) {
              if (!advance()) return;
              if (lex->next != tk_word) {
                std::wstring diagnostic;
                diagnostic += L"Function parameter is nessasary.\r\n";
                diagnostic += L"(仮引数が必要です)";
                return fail(diagnostic, lex->line);
              }
            }
            args.push_back(lex->word);
            if (!advance()) return;
            if (lex->next != tk_comma) break;
            if (!advance()) return;
          }
          if (lex->next != tk_close_par) {
            std::wstring diagnostic;
            diagnostic += L"\")\" is nessasary.\r\n";
            diagnostic += L"(\")\"が必要です)";
            return fail(diagnostic, lex->line);
          }
          if (!advance()) return;
        }
      } else {
        // 互換性のため空の括弧だけ許す
        if (lex->next == tk_open_par) {
          if (!advance()) return;
          if (lex->next != tk_close_par) {
            std::wstring diagnostic;
            diagnostic += L"\")\" is nessasary.\r\n";
            diagnostic += L"(\")\"が必要…というか\"(\"要らんです)";
            return fail(diagnostic, lex->line);
          }
          if (!advance()) return;
        }
      }
      parse_block(s->sub, &args, s->sub->kind == CompiledScript::bk_function);
      if (error) return;
      need_semicolon = false;
    }

    // セミコロンが無いと継続しない
    if (need_semicolon && lex->next != tk_semicolon) break;

    if (lex->next == tk_semicolon) {
      if (!advance()) return;
    }
  }
}

void Parser::parse_inline_block(CompiledScript::block* block, CompiledScript::block_kind kind) {
  CompiledScript::block* b = engine->new_block(static_cast<int>(block->level) + 1, kind);
  parse_block(b, nullptr, false);
  if (error) return;
  block->codes.push_back(code(lex->line, CompiledScript::pc_call, b, 0));
}

void Parser::parse_block(CompiledScript::block* block, std::vector<std::string> const* args, bool adding_result) {
  if (lex->next != tk_open_cur) {
    std::wstring diagnostic;
    diagnostic += L"\"{\" is nessasary.\r\n";
    diagnostic += L"(\"{\"が必要です)";
    return fail(diagnostic, lex->line);
  }
  if (!advance()) return;

  frame.emplace_back(block->kind);

  scan_current_scope(static_cast<int>(block->level), args, adding_result);
  if (error) return;

  if (args != nullptr) {
    for (unsigned i = 0; i < args->size(); ++i) {
      symbol* s = search((*args)[i]);
      block->codes.push_back(code(lex->line, CompiledScript::pc_assign, s->level, s->variable));
    }
  }
  parse_statements(block);
  if (error) return;

  frame.pop_back();

  if (lex->next != tk_close_cur) {
    std::wstring diagnostic;
    diagnostic += L"\"}\" is nessasary.\r\n";
    diagnostic += L"(\"}\"が必要です)";
    return fail(diagnostic, lex->line);
  }
  if (!advance()) return;
}

auto CompiledScript::parse(std::span<char const> source, std::span<NativeFunction const> functions, bool cached)
  -> void {
  Scanner lex(source.data(), source.data() + source.size(), dialect_.syntax);
  Parser  parser(this, &lex, static_cast<int>(functions.size()), functions.data(), cached);
  error_ = parser.error;
  if (error_) {
    error_message_ = std::move(parser.error_message);
    error_line_    = parser.error_line;
  } else if (!cached) events = std::move(parser.events);
}
}  // namespace engine::script
