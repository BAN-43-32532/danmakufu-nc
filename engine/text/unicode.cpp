module;
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <windows.h>
module dnh.engine.unicode;

namespace engine::text {
namespace {
static_assert(sizeof(wchar_t) == 2);
constexpr auto invalid = std::unexpected(error::invalid_stream);

[[nodiscard]] auto widen(std::string_view text, unsigned page) -> result<std::wstring> {
  if (text.empty()) return std::wstring{};
  if (text.size() > INT_MAX) return invalid;
  auto const count =
    MultiByteToWideChar(page, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0);
  if (!count) return invalid;
  std::wstring result(static_cast<std::size_t>(count), L'\0');
  if (
    MultiByteToWideChar(page, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), result.data(), count)
    != count
  )
    return invalid;
  return result;
}

[[nodiscard]] auto valid(std::wstring_view text) noexcept -> bool {
  while (!text.empty())
    if (!scalar(take_point(text))) return false;
  return true;
}

[[nodiscard]] auto likely_le(std::string_view bytes) noexcept -> bool {
  if (bytes.size() < 4 || bytes.size() % 2 != 0) return false;
  std::size_t high{}, low{};
  for (std::size_t i = 0; i < bytes.size(); i += 2) {
    if (bytes[i] == '\0') ++low;
    if (
      bytes[i + 1] == '\0'
      && ((bytes[i] >= 32 && bytes[i] <= 126) || bytes[i] == '\t' || bytes[i] == '\r' || bytes[i] == '\n')
    )
      ++high;
  }
  return high >= 2 && high > low * 2 && high * 8 >= bytes.size();
}
}  // namespace

auto from_utf8(std::string_view text) -> result<std::wstring> { return widen(text, CP_UTF8); }

auto utf8_byte_count(std::wstring_view text) noexcept -> std::size_t {
  if (text.empty() || text.size() > INT_MAX) return 0;
  return static_cast<std::size_t>(WideCharToMultiByte(
    CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr
  ));
}

auto to_utf8(std::wstring_view text) -> result<std::string> {
  if (text.empty()) return std::string{};
  auto const size = utf8_byte_count(text);
  if (!size) return invalid;
  std::string out(size, '\0');
  if (!WideCharToMultiByte(
        CP_UTF8,
        WC_ERR_INVALID_CHARS,
        text.data(),
        static_cast<int>(text.size()),
        out.data(),
        static_cast<int>(size),
        nullptr,
        nullptr
      ))
    return invalid;
  return out;
}

auto append_point(std::wstring& output, char32_t cp) -> void {
  if (!scalar(cp)) cp = 0xfffd;
  if (cp < 0x10000) {
    output.push_back(static_cast<wchar_t>(cp));
    return;
  }
  cp -= 0x10000;
  output.push_back(static_cast<wchar_t>(0xd800 + (cp >> 10u)));
  output.push_back(static_cast<wchar_t>(0xdc00 + (cp & 1023u)));
}

auto code_point_count(std::wstring_view text) noexcept -> std::size_t {
  std::size_t count{};
  while (!text.empty()) {
    if (!scalar(take_point(text))) return 0;
    ++count;
  }
  return count;
}

auto to_utf32(std::wstring_view text) -> result<std::u32string> {
  std::u32string points;
  points.reserve(text.size());
  while (!text.empty()) {
    auto const point = take_point(text);
    if (!scalar(point)) return invalid;
    points.push_back(point);
  }
  return points;
}

auto from_utf32(std::u32string_view points) -> result<std::wstring> {
  std::wstring text;
  text.reserve(points.size());
  for (auto cp: points) {
    if (!scalar(cp)) return invalid;
    append_point(text, cp);
  }
  return text;
}

auto decode_text(std::span<std::byte const> bytes) -> result<DecodedText> {
  if (bytes.empty()) return DecodedText{};
  std::string_view const data(reinterpret_cast<char const*>(bytes.data()), bytes.size());
  using enum Encoding;
  auto const bom = data.starts_with("\xef\xbb\xbf");
  auto const le = data.starts_with("\xff\xfe"), be = data.starts_with("\xfe\xff");
  if (!bom && (le || be || likely_le(data))) {
    if (data.size() % 2) return invalid;
    auto const   start = le || be ? 2u : 0u;
    std::wstring out;
    out.reserve((bytes.size() - start) / 2);
    for (std::size_t i = start; i < bytes.size(); i += 2) {
      auto const low  = std::to_integer<unsigned>(bytes[i + unsigned(be)]);
      auto const high = std::to_integer<unsigned>(bytes[i + unsigned(!be)]);
      out.push_back(static_cast<wchar_t>(low | (high << 8u)));
    }
    if (!valid(out)) return invalid;
    return DecodedText{std::move(out), be ? utf16_be_bom : le ? utf16_le_bom : utf16_le};
  }
  auto wide = from_utf8(data.substr(bom ? 3 : 0));
  if (wide) return DecodedText{std::move(*wide), bom ? utf8_bom : utf8};
  if (bom) return invalid;
  wide = widen(data, 932);
  if (!wide) return invalid;
  return DecodedText{std::move(*wide), cp932};
}
}  // namespace engine::text
