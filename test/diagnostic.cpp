import std;
import dnc.engine.script.vm;
import dnc.engine.script.host;
import dnc.engine.script.dialect;
import dnc.engine.script.diagnostic;

namespace {
using namespace engine::script;
using diagnostic::Code;
using diagnostic::Language;

auto check(bool value, std::source_location where = std::source_location::current()) -> void {
  if (!value) {
    std::println("Diagnostic test failed at line {}", where.line());
    std::terminate();
  }
}
}  // namespace

auto main() -> int {
  Runtime                      runtime;
  CompiledScript::Installation install{runtime};
  TypeRegistry                 types;
  LineMap                      lines;
  check(lines.add(L"main.dnh", 1, 3));
  check(lines.add(L"helper.dnh", 2, 2));
  auto const source = std::string{"let n=1;\n// helper\nlet m=absent;\n"};
  for (auto const& input: {std::vector<char>(source.begin(), source.end()), IncludeExpander::normalize(source)}) {
    CompiledScript unit;
    check(!unit.compile(types, input, {}));
    auto const original = unit.error_message();
    auto const en       = diagnostic::describe(unit, Language::en, lines);
    auto const zh       = diagnostic::describe(unit, Language::zh_cn, lines);
    auto const ja       = diagnostic::describe(unit, Language::ja, lines);
    auto const pos      = source.find("absent");
    auto const expected = input.size() == source.size() ? pos : sizeof(char16_t) * (pos + 1);
    check(en.offset == expected && unit.error_line() == 3);
    check(zh.path == "helper.dnh" && zh.line == 2 && zh.code == Code::undefined);
    check(en.message == "absent is not defined.");
    check(zh.message == "未定义标识符 absent");
    check(ja.message == "識別子が定義されていません absent");
    check(unit.error_message() == original);
  }
  auto const repeated  = std::string{"let sample;\nlet sample;"};
  auto const audit     = audit_source(repeated, DialectProfile::ph3_woo_default());
  auto const collision = diagnostic::describe(audit, Language::zh_cn, lines);
  check(collision.offset == repeated.rfind("sample") && collision.code == Code::scope_variable);
  check(collision.line == 1 && collision.path == "helper.dnh");
  auto const file = diagnostic::describe(L"#Include file is not found[lib.dnh].", 1, 0, Language::zh_cn, lines);
  check(file.code == Code::missing_file && file.message == "找不到包含文件 lib.dnh");
  auto const other = diagnostic::describe(L"original", 4, 0, Language::ja, lines);
  check(other.code == Code::unknown && other.message == "original" && other.line == 3 && other.path == "main.dnh");
}
