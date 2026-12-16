#include <cstdlib>
#include <expected>
#include <span>
#include <string>
#include <string_view>
import dnh.engine.core.types;
import dnh.engine.unicode;

namespace {
using namespace engine::text;

void check(bool ok) {
  if (!ok) std::abort();
}

auto decode(std::string_view bytes) { return decode_text(std::as_bytes(std::span(bytes))); }

void expect(std::string_view bytes, Encoding encoding, std::wstring_view expected) {
  auto r = decode(bytes);
  check(r && r->encoding == encoding && r->text == expected);
}
}  // namespace

int main() {
  using namespace std::literals;
  using enum Encoding;
  expect("\xb6\x93\xfa\x96\x7b", cp932, L"ｶ日本");
  expect("\xc0\xaf", cp932, L"ﾀｯ");
  expect("A𠀋🌟日", utf8, L"A𠀋🌟日");
  expect("\xef\xbb\xbf日本", utf8_bom, L"日本");
  expect("A\0B\0\x3c\xd8\x1f\xdf"sv, utf16_le, L"AB🌟");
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
}
