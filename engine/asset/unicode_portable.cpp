module dnc.engine.asset.unicode;
import std;
import dnc.vendor.codepage;

namespace engine::text {
auto decode_ansi(std::string_view input, unsigned page) -> result<std::wstring> {
  if (page == 65001 || !page) return from_utf8(input);
  auto const bytes = codepage::convert(input, page, true);
  if (!bytes) return std::unexpected(error::invalid_stream);
  return from_utf8(*bytes);
}

auto from_codepage(std::string_view input, unsigned page) -> std::wstring {
  if (page == 65001 || !page) return from_utf8(input).value_or(std::wstring{});
  auto const bytes = codepage::convert(input, page, true, true);
  if (!bytes) return {};
  return from_utf8(*bytes).value_or(std::wstring{});
}

auto to_codepage(std::wstring_view input, unsigned page) -> std::string {
  auto utf8 = to_utf8(input);
  if (!utf8) return {};
  if (page == 65001 || !page) return std::move(*utf8);
  return codepage::convert(*utf8, page, false, true).value_or("");
}

auto win32_error_message(std::uint32_t code) -> std::wstring {
  return from_utf8(std::error_code{static_cast<int>(code), std::system_category()}.message()).value_or(L"");
}
}  // namespace engine::text
