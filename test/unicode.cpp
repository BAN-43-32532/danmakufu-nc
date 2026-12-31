import std;
import dnc.engine.core.type;
import dnc.engine.asset.unicode;
import dnc.engine.script;
import dnc.engine.script.host;
import dnc.engine.script.dialect;

namespace {
using namespace engine::text;

void check(bool ok) {
  if (!ok) std::terminate();
}

auto decode(std::string_view bytes) { return decode_text(std::as_bytes(std::span(bytes))); }

auto utf16_le_bytes(std::wstring_view text) -> std::string {
  std::string out;
  out.reserve(text.size() * 2);
  for (wchar_t ch: text) {
    auto const unit = static_cast<unsigned>(ch);
    out.push_back(static_cast<char>(unit & 0xffu));
    out.push_back(static_cast<char>((unit >> 8u) & 0xffu));
  }
  return out;
}

void expect(std::string_view bytes, Encoding encoding, std::wstring_view expected) {
  auto r = decode(bytes);
  check(r && r->encoding == encoding && r->text == expected);
}

auto bomless_utf8() -> void {
  constexpr std::wstring_view mixed{L"A\U0001f680日"};
  auto const                  encoded = utf16_units(mixed);
  check(encoded == u"A\U0001f680日" && encoded.size() == 4 && utf16_unit_count(mixed) == 4);
  check(read_utf16(std::as_bytes(std::span{encoded})) == mixed);
  auto swapped = encoded;
  for (auto& unit: swapped) unit = std::byteswap(unit);
  check(read_utf16(std::as_bytes(std::span{swapped}), true) == mixed);
  using enum Encoding;
  expect("\xc3\xbd", utf8, L"ý");
  expect("\xc2\xb0", utf8, L"°");
  expect("\xca\xb0", utf8, L"\u02b0");
  expect("éüñ ©×± ΩЯ", utf8, L"éüñ ©×± ΩЯ");
  expect(
    "\xc2\x81\x41",
    utf8,
    L"\x81"
    L"A"
  );
}

auto replacement_cases() -> void {
  check(replace_all({.source = L"ababa", .pattern = L"a", .replacement = L"X"}) == L"XbXbX");
  check(replace_all({.source = L"ababa", .pattern = L"a", .replacement = L"X", .limit = 2, .start = 1}) == L"abXbX");
  check(replace_all({.source = L"abc", .pattern = L"", .replacement = L"X"}) == L"abc");
  check(replace_all({.source = L"", .pattern = L"", .replacement = L"X"}).empty());
  check(replace_all({.source = L"abc", .pattern = L"a", .replacement = L"X", .limit = 0}) == L"abc");
  check(replace_all({.source = L"abc", .pattern = L"a", .replacement = L"X", .start = 4}) == L"abc");
}

auto script_encodings(std::wstring_view text) {
  auto utf8 = to_utf8(text).value();
  auto le   = utf16_le_bytes(text);
  auto be   = le;
  for (std::size_t i = 0; i < be.size(); i += 2) std::swap(be[i], be[i + 1]);
  return std::array{to_codepage(text, 932), utf8, "\xff\xfe" + le, "\xfe\xff" + be, "\xef\xbb\xbf" + utf8, le};
}

void script_pairs() {
  using namespace engine::script;
  constexpr std::wstring_view root  = LR"(#東方弾幕風[Package]
#Title["日本語"]
#Text["ｶ漢字"]
#include "./part.txt"
@Initialize { CheckPart(); WriteLog("本文ｶ"); }
@MainLoop {})";
  constexpr std::wstring_view part  = LR"(function CheckPart() { WriteLog("確認ｶ"); })";
  auto                        roots = script_encodings(root), parts = script_encodings(part);
  auto                        identity = [](std::wstring path) { return path; };
  for (auto const& main_bytes: roots) {
    for (auto const& included: parts) {
      check(decode(main_bytes).value().text == root && decode(included).value().text == part);
      auto read =
        [&](std::wstring const& path, std::optional<unsigned> size) -> std::expected<IncludeInput, ReadError> {
        check(path == L"/part.txt" && !size);
        return IncludeInput{
          IncludeExpander::normalize(included),
          fingerprint(std::as_bytes(std::span(included))),
          static_cast<unsigned>(included.size())
        };
      };
      LineMap lines;
      auto    result = IncludeExpander::expand({read, identity, identity, L"/"}, L"/main", main_bytes, lines, {}, {});
      check(result && result->dependencies.inputs.size() == 1 && lines.path_at(4) == L"/part.txt");
      auto const expanded = decode_text(std::as_bytes(std::span(result->source))).value().text;
      check(expanded.contains(part) && expanded.contains(L"本文ｶ") && !expanded.contains(L"#include"));
    }
  }
}
}  // namespace

int main() {
  script_pairs();
  using namespace std::literals;
  using enum Encoding;
  auto preferred = [](std::string_view bytes, CodepagePreference page) {
    return decode_text(std::as_bytes(std::span(bytes)), page);
  };
  constexpr auto gbk       = CodepagePreference::cp936;
  constexpr auto forced932 = CodepagePreference::cp932;
  constexpr auto strict8   = CodepagePreference::utf8;
  expect("\xb9\xfa", cp936, L"国");
  check(!preferred("\xb9\xfa", forced932));
  check(!preferred("\xb9\xfa", strict8));
  check(!preferred("\x83\x65\x83\x58\x83\x67", strict8));
  auto country = preferred("\xb9\xfa", gbk);
  check(country && country->encoding == cp936 && country->text == L"国");
  expect("\xd6\xd0", cp932, L"ﾖﾐ");
  auto middle = preferred("\xd6\xd0", gbk);
  check(middle && middle->encoding == cp936 && middle->text == L"中");
  for (auto page: {gbk, forced932, strict8, CodepagePreference::automatic}) {
    check(preferred("日本語UTF8", page)->text == L"日本語UTF8");
    check(preferred("\xef\xbb\xbf\xc3\xbd", page)->encoding == utf8_bom);
    check(preferred("\xfe\xff\xd8\x3c\xdf\x1f", page)->text == L"🌟");
    check(preferred(utf16_le_bytes(L"test"), page)->encoding == utf16_le);
  }
  check(preferred("\xc3\xbd", gbk)->text == L"ý");
  expect("\xb6\x93\xfa\x96\x7b", cp932, L"ｶ日本");
  expect("\xc0\xaf", cp932, L"ﾀｯ");
  bomless_utf8();
  check(preferred("\xc3\xbd", forced932)->text == L"ý");
  check(preferred("\xc2\xb0", forced932)->text == L"°");
  check(preferred("\xca\xb0", forced932)->text == L"\u02b0");
  expect("\x83\x65\x83\x58\x83\x67", cp932, L"テスト");
  expect("A𠀋🌟日", utf8, L"A𠀋🌟日");
  expect("日本語UTF8", utf8, L"日本語UTF8");
  expect("caf\xc3\xa9日本語", utf8, L"caf\u00e9日本語");
  expect("\xef\xbb\xbf日本", utf8_bom, L"日本");
  expect("\xef\xbb\xbf\xc3\xbd", utf8_bom, L"\u00fd");
  expect("A\0B\0\x3c\xd8\x1f\xdf"sv, utf16_le, L"AB🌟");
  constexpr auto cjk_heavy = L"A=日本語文字列テスト確認用データ長め"sv;
  expect(utf16_le_bytes(cjk_heavy), utf16_le, cjk_heavy);
  constexpr auto cjk_newline = L"日本語文字列\n確認"sv;
  expect(utf16_le_bytes(cjk_newline), utf16_le, cjk_newline);
  expect("\xff\xfe\x3c\xd8\x1f\xdf", utf16_le_bom, L"🌟");
  expect("\xfe\xff\xd8\x3c\xdf\x1f", utf16_be_bom, L"🌟");
  expect("A\0B"sv, utf8, L"A\0B"sv);
  for (auto bad:
       {"\xc0\xaf", "\xe0\x80\x80", "\xed\xa0\x80", "\xf4\x90\x80\x80", "\x80", "\xe2\x82", "\xf0\x9f\x8c!"}) {
    check(!from_utf8(bad));
    check(!decode(std::string("\xef\xbb\xbf") + bad));
  }
  check(!decode("\xff\xfe\x01") && !decode("\xfe\xff\xd8\x3c") && !decode("\xff\xfe\x1f\xdf"));
  constexpr auto wide = L"A𠀋🌟日"sv;
  check(utf8_byte_count(wide) == 12 && utf16_unit_count(wide) == 6 && code_point_count(wide) == 4);
  check(to_utf32(wide) == U"A𠀋🌟日" && from_utf32(U"A𠀋🌟日") == wide);
  check(to_utf8(wide) == "A𠀋🌟日" && from_utf8("A𠀋🌟日") == wide);
  check(!from_utf32(std::u32string(1, 0xd800)) && !to_utf8(std::wstring(1, 0xd800)));
  check(truncate_points(L"1234567🌟9", 8) == L"1234567🌟");
  check(truncate_points(L"12345678🌟", 8) == L"12345678");
  check(truncate_points(L"1234567\xd800", 8) == L"1234567\xfffd");
  auto parsed = split_command_line(L"  --gpu=auto  \"--title=a b\" \t --mute=1 ");
  check(
    parsed
    && parsed->size() == 3
    && (*parsed)[0] == L"--gpu=auto"
    && (*parsed)[1] == L"--title=a b"
    && (*parsed)[2] == L"--mute=1"
  );
  check(split_command_line(L"   ")->empty());
  check(!split_command_line(L"\"unterminated"));
  check(parse_bool_flag("1").value_or(false) && parse_bool_flag("true").value_or(false));
  check(!parse_bool_flag("0").value_or(true) && !parse_bool_flag("false").value_or(true));
  check(!parse_bool_flag("") && !parse_bool_flag("yes"));
  auto const sjis = to_codepage(L"確認", 932);
  check(!sjis.empty() && from_codepage(sjis, 932) == L"確認");
  check(!win32_error_message(0).empty());
  replacement_cases();
  check(trim_legacy_wide(L" \t hello \r\n ") == L"hello");
  auto const timed = parse_timed_tokens(" 10 SHOT\n 25 OK \r\n");
  check(timed && timed->size() == 2 && (*timed)[0].frame == 10 && (*timed)[0].token == "SHOT");
  check(!parse_timed_tokens("10") && !parse_timed_tokens("abc SHOT"));
}
