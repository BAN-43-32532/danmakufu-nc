export module dnc.engine.script.diagnostic;
import std;
import dnc.engine.script.vm;
import dnc.engine.script.host;
import dnc.engine.asset.unicode;

export namespace engine::script::diagnostic {
enum class Language : std::uint8_t { en, zh_cn, ja };
enum class Code : std::uint8_t {
  arity,
  operator_missing,
  undefined,
  open_parenthesis,
  close_parenthesis,
  range,
  assign,
  inner_event,
  closing_bracket,
  in_keyword,
  return_context,
  open_block,
  vertical,
  close_block,
  include_disabled,
  initializer,
  constant_write,
  routine_write,
  builtin_collision,
  equality,
  duplicate_parameter,
  duplicate_signature,
  duplicate_symbol,
  duplicate_variable,
  procedure_type,
  procedure_argument,
  top_event,
  each_open,
  for_open,
  array_close,
  counters_close,
  step_close,
  condition_end,
  subscript_close,
  iteration_separator,
  array_type,
  assignment,
  async_block,
  parameter_name,
  routine_name,
  statement,
  variable_name,
  function_parameter,
  name_collision,
  argument_count,
  expression,
  float_literal,
  function_reference,
  identifier,
  integer_literal,
  iterator_name,
  numeric_literal,
  parameter,
  routine_declaration,
  token,
  variable_declaration,
  void_expression,
  period,
  constant_counter,
  parameter_list,
  ternary,
  return_type,
  routine_conflict,
  override_arity,
  nesting,
  size,
  comments_disabled,
  symbol,
  expected_name,
  character,
  repeated_type,
  syntax,
  comment_end,
  string_end,
  void_variable,
  scope_variable,
  variable_call,
  function_pointer,
  break_context,
  continue_context,
  procedure_call,
  character_length,
  invalid_path,
  line_break,
  missing_file,
  invalid_encoding,
  invalid_root,
  invalid_line,
  invalid_origin,
  macro_name,
  directive,
  directive_text,
  alternate,
  end_condition,
  end_file,
  unknown
};

struct Report {
  Code          code{Code::unknown};
  std::uint32_t offset{};
  int           line{};
  std::string   path, message;
};
}  // namespace engine::script::diagnostic

namespace engine::script::diagnostic {
namespace {
enum class Shape : std::uint8_t { exact, prefix, suffix, file };

struct Entry {
  std::string_view original, chinese, japanese;
  Shape            shape{Shape::exact};
};

// The compatibility API exposes frozen bilingual text. Decode only its first
// line so translated callers can share the same parser and error precedence.
constexpr auto catalog = std::to_array<Entry>({
  {" incorrect number of parameters. Check to make sure you have the correct number of parameters.",
   "参数个数不正确", "引数の数が違います",
   Shape::suffix},
  {" is not defined as an operator.", "未定义此运算符", "演算子が定義されていません", Shape::suffix},
  {" is not defined.", "未定义标识符", "識別子が定義されていません", Shape::suffix},
  {"\"(\" is nessasary.", "缺少左圆括号", "開き丸括弧が必要です"},
  {"\")\" is nessasary.", "缺少右圆括号", "閉じ丸括弧が必要です"},
  {"\"..\" is nessasary.", "缺少范围运算符 ..", "範囲演算子 .. が必要です"},
  {"\"=\" is nessasary.", "缺少赋值符号 =", "代入記号 = が必要です"},
  {"\"@\" cannot use in inner function and task.",
   "函数和任务内部不能声明事件", "関数やタスクの中ではイベントを宣言できません"},
  {"\"]\" is nessasary.", "缺少右方括号", "閉じ角括弧が必要です"},
  {"\"in\" is nessasary.", "缺少 in", "in が必要です"},
  {"\"return\" can call in function only.", "只能在函数中使用 return", "return は関数内でのみ使用できます"},
  {"\"{\" is nessasary.", "缺少左花括号", "開き波括弧が必要です"},
  {"\"|\" is nessasary.", "缺少竖线", "縦線が必要です"},
  {"\"}\" is nessasary.", "缺少右花括号", "閉じ波括弧が必要です"},
  {"#include disabled", "当前方言禁用了 #include", "この方言では #include を使用できません"},
  {"A constant requires an initializer", "常量必须有初始值", "定数には初期値が必要です"},
  {"Cannot assign to a constant", "不能给常量赋值", "定数には代入できません"},
  {"Cannot assign to a routine", "不能给例程赋值", "ルーチンには代入できません"},
  {"Cannot overload builtin: ", "不能重载内置函数", "組み込み関数は多重定義できません", Shape::prefix},
  {"Do you not mistake it for \"==\"?", "这里需要比较运算符 ==", "ここでは比較演算子 == が必要です"},
  {"Duplicate parameter: ", "参数名重复", "引数名が重複しています", Shape::prefix},
  {"Duplicate routine signature", "例程签名重复", "ルーチンのシグネチャが重複しています"},
  {"Duplicate symbol: ", "符号重复", "シンボルが重複しています", Shape::prefix},
  {"Duplicate variable: ", "变量名重复", "変数名が重複しています", Shape::prefix},
  {"Events and subroutines cannot declare a return type",
   "事件和子程序不能声明返回类型", "イベントとサブルーチンには戻り値の型を指定できません"},
  {"Events and subroutines cannot declare parameters",
   "事件和子程序不能声明参数", "イベントとサブルーチンには引数を指定できません"},
  {"Events must be declared at top level", "事件必须在顶层声明", "イベントは最上位で宣言してください"},
  {"Expected '(' after each", "each 后缺少左圆括号", "each の後に開き丸括弧が必要です"},
  {"Expected '(' after for", "for 后缺少左圆括号", "for の後に開き丸括弧が必要です"},
  {"Expected ')' after array", "数组后缺少右圆括号", "配列の後に閉じ丸括弧が必要です"},
  {"Expected ')' after counters", "计数器后缺少右圆括号", "カウンタの後に閉じ丸括弧が必要です"},
  {"Expected ')' after for step", "for 步进表达式后缺少右圆括号", "for の更新式の後に閉じ丸括弧が必要です"},
  {"Expected ';' after condition", "条件表达式后缺少分号", "条件式の後にセミコロンが必要です"},
  {"Expected ']'", "下标后缺少右方括号", "添字の後に閉じ角括弧が必要です"},
  {"Expected 'in' or ':'", "缺少 in 或冒号", "in またはコロンが必要です"},
  {"Expected array type", "这里需要数组类型", "配列型が必要です"},
  {"Expected assignment", "这里需要赋值语句", "代入文が必要です"},
  {"Expected block after async", "async 后缺少代码块", "async の後にブロックが必要です"},
  {"Expected parameter name", "缺少参数名", "引数名が必要です"},
  {"Expected routine name", "缺少例程名", "ルーチン名が必要です"},
  {"Expected statement", "这里需要语句", "文が必要です"},
  {"Expected variable name", "缺少变量名", "変数名が必要です"},
  {"Function parameter is nessasary.", "缺少函数参数", "関数の引数が必要です"},
  {"Functions and variables of the same name are declared in the same scope.",
   "同一作用域内的函数或变量重名", "同じスコープ内で関数または変数の名前が重複しています"},
  {"Invalid argument count", "参数个数无效", "引数の数が無効です"},
  {"Invalid expression.", "表达式无效", "式が無効です"},
  {"Invalid floating point literal", "浮点字面量无效", "浮動小数点リテラルが無効です"},
  {"Invalid function reference", "函数引用无效", "関数参照が無効です"},
  {"Invalid identifier", "标识符无效", "識別子が無効です"},
  {"Invalid integer literal", "整数字面量无效", "整数リテラルが無効です"},
  {"Invalid iteration variable", "迭代变量无效", "反復変数が無効です"},
  {"Invalid number literal", "数值字面量无效", "数値リテラルが無効です"},
  {"Invalid parameter", "参数无效", "引数が無効です"},
  {"Invalid routine declaration", "例程声明无效", "ルーチン宣言が無効です"},
  {"Invalid token", "词法单元无效", "トークンが無効です"},
  {"Invalid variable declaration", "变量声明无效", "変数宣言が無効です"},
  {"Invalid void value", "不能在这里使用 void 值", "ここでは void 値を使用できません"},
  {"It's script does not allow to alone period", "不能单独使用句点", "ピリオドを単独で使用できません"},
  {"Loop counter cannot be const", "循环计数器不能是常量", "ループカウンタを定数にはできません"},
  {"Missing ')' in parameter list", "参数列表缺少右圆括号", "引数リストに閉じ丸括弧が必要です"},
  {"Missing ':' in conditional expression", "条件表达式缺少冒号", "条件式にコロンが必要です"},
  {"Missing '>' in return type", "返回类型后缺少右尖括号", "戻り値の型の後に閉じ山括弧が必要です"},
  {"Name already used by a routine", "例程已经使用了这个名字", "この名前はすでにルーチンで使用されています"},
  {"Overwriting function does not allow to different argument count.",
   "覆盖函数时必须保持参数个数一致", "関数の上書き時には引数の数を変えられません"},
  {"Script nesting limit exceeded", "脚本嵌套过深", "スクリプトの入れ子が深すぎます"},
  {"Script too large", "脚本过大", "スクリプトが大きすぎます"},
  {"Slash comments disabled", "当前方言禁用了斜线注释", "この方言ではスラッシュによるコメントを使用できません"},
  {"Symbol name is nessasary.", "缺少符号名", "シンボル名が必要です"},
  {"The symbol name is nessasary.", "这里需要符号名", "ここにはシンボル名が必要です"},
  {"There is a strange character.", "字符无效，请检查引号", "文字が無効です。引用符を確認してください"},
  {"Type already specified", "类型已指定", "型はすでに指定されています"},
  {"Unable to be interpreted (Don't forget \";\"s).",
   "无法解析脚本，请检查分号", "スクリプトを解析できません。セミコロンを確認してください"},
  {"Unterminated comment", "注释未闭合", "コメントが閉じていません"},
  {"Unterminated string literal", "字符串未闭合", "文字列が閉じていません"},
  {"Variable cannot be void", "变量类型不能是 void", "変数の型に void は指定できません"},
  {"Variables of the same name are declared in the same scope.",
   "同一作用域内的变量重名", "同じスコープ内で変数名が重複しています"},
  {"You cannot call a variable as if it were a function or a subroutine.",
   "变量不能作为函数或子程序调用", "変数を関数やサブルーチンとして呼び出すことはできません"},
  {"__funcptr requires a function name", "__funcptr 需要函数名", "__funcptr には関数名が必要です"},
  {"break outside loop", "break 只能在循环中使用", "break はループ内でのみ使用できます"},
  {"continue outside loop", "continue 只能在循环中使用", "continue はループ内でのみ使用できます"},
  {"sub and task cannot call in the statement.",
   "不能在此表达式中调用子程序或任务", "この式ではサブルーチンやタスクを呼び出せません"},
  {"文字型の値の長さは1だけです", "字符字面量必须包含一个字符", "文字リテラルには一文字だけ指定してください"},
  {"Invalid #include path", "包含路径无效", "インクルードパスが無効です"},
  {"New line is not found after #include.", "#include 后缺少换行符", "#include の後に改行が必要です"},
  {"#Include file is not found[", "找不到包含文件", "インクルードファイルが見つかりません", Shape::file},
  {"Invalid text encoding: ", "文本编码无效", "文字コードが無効です", Shape::prefix},
  {"Invalid root line count", "主脚本的行数无效", "ルートスクリプトの行数が無効です"},
  {"Invalid include line", "包含指令的行号无效", "インクルード行の番号が無効です"},
  {"Invalid include line: ", "包含指令的行号无效", "インクルード行の番号が無効です", Shape::prefix},
  {"Missing macro name after #", "预处理指令缺少宏名", "プリプロセッサ指令にマクロ名が必要です", Shape::prefix},
  {"Unmatched #", "预处理指令不匹配", "プリプロセッサ指令が対応していません", Shape::prefix},
  {"Unexpected text after #",
   "预处理指令后有多余文本", "プリプロセッサ指令の後に余分なテキストがあります",
   Shape::prefix},
  {"Duplicate #else directive", "#else 重复出现", "#else が重複しています"},
  {"Missing #endif", "缺少 #endif", "#endif が必要です"},
  {"Scanner::Next: End-of-file already reached. -> ",
   "字符串在文件末尾仍未闭合", "文字列が閉じる前にファイルの末尾に達しました",
   Shape::prefix}
});
static_assert(catalog.size() == std::to_underlying(Code::unknown));

[[gnu::cold]] auto translate(Report& out, std::string_view input, Language language) -> void {
  auto const first = input.substr(0, input.find_first_of("\r\n"));
  for (std::size_t i{}; i < catalog.size(); ++i) {
    auto const&      entry = catalog[i];
    auto const       key   = entry.original;
    std::string_view argument;
    switch (entry.shape) {
    case Shape::exact:
      if (first != key) continue;
      break;
    case Shape::file:
      if (!first.starts_with(key) || !first.ends_with("].")) continue;
      argument = first.substr(key.size(), first.size() - key.size() - std::string_view{"]."}.size());
      break;
    case Shape::prefix:
      if (!first.starts_with(key)) continue;
      argument = first.substr(key.size());
      break;
    case Shape::suffix:
      if (!first.ends_with(key)) continue;
      argument = first.substr(0, first.size() - key.size());
      break;
    }
    out.code = static_cast<Code>(i);
    if (language == Language::en) {
      out.message = out.code == Code::character_length ? "A character literal must contain one character." : first;
    } else {
      out.message = language == Language::ja ? entry.japanese : entry.chinese;
      if (!argument.empty()) out.message.append(" ").append(argument);
    }
    return;
  }
  out.message = input;
}
}  // namespace

// The offset refers to the expanded buffer. Resolve the display line once
// using the same include boundaries that the host used during compilation.
export [[nodiscard, gnu::cold]] auto
describe(std::wstring_view message, int line, std::uint32_t offset, Language language, LineMap const& lines) -> Report {
  Report result{.offset = offset, .line = line, .path = {}, .message = {}};
  if (message.empty()) return result;
  if (line > 0) {
    auto const origin = lines.lookup(line);
    if (origin.line_start > 0) {
      result.path = text::to_utf8(origin.path).value_or(std::string{});
      result.line = origin.line_start_original + (line - origin.line_start);
    }
  }
  translate(result, text::to_utf8(message).value_or(std::string{}), language);
  return result;
}

export [[nodiscard, gnu::cold]] auto describe(CompiledScript const& script, Language language, LineMap const& lines)
  -> Report {
  return describe(script.error_message(), script.error_line(), script.error_offset(), language, lines);
}

export [[nodiscard, gnu::cold]] auto describe(SourceAudit const& audit, Language language, LineMap const& lines)
  -> Report {
  return describe(audit.error, audit.line, audit.offset, language, lines);
}
}  // namespace engine::script::diagnostic
