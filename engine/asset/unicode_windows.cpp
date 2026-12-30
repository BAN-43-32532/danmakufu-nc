module;
#include <version>
#include <windows.h>
module dnc.engine.asset.unicode;
import std;

namespace engine::text {
namespace {
constexpr auto invalid = std::unexpected(error::invalid_stream);

[[nodiscard]] auto widen_with_flags(std::string_view text, unsigned page, DWORD flags) -> result<std::wstring> {
  if (text.empty()) return std::wstring{};
  if (text.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) return invalid;
  auto const count = MultiByteToWideChar(page, flags, text.data(), static_cast<int>(text.size()), nullptr, 0);
  if (count <= 0) return invalid;
  std::wstring result(static_cast<std::size_t>(count), L'\0');
  if (MultiByteToWideChar(page, flags, text.data(), static_cast<int>(text.size()), result.data(), count) != count)
    return invalid;
  return result;
}
}  // namespace

auto decode_ansi(std::string_view input, [[maybe_unused]] unsigned page) -> result<std::wstring> {
  return widen_with_flags(input, page, MB_ERR_INVALID_CHARS);
}

auto from_codepage(std::string_view text, [[maybe_unused]] unsigned page) -> std::wstring {
  return widen_with_flags(text, page, 0).value_or(std::wstring{});
}

auto to_codepage(std::wstring_view text, [[maybe_unused]] unsigned page) -> std::string {
  if (text.empty() || text.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) return {};
  int const bytes =
    WideCharToMultiByte(page, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
  if (bytes <= 0) return {};
  std::string out(static_cast<std::size_t>(bytes), '\0');
  if (
    WideCharToMultiByte(page, 0, text.data(), static_cast<int>(text.size()), out.data(), bytes, nullptr, nullptr)
    != bytes
  )
    return {};
  return out;
}

auto win32_error_message(std::uint32_t code) -> std::wstring {
  std::wstring message(256, L'\0');
  // FormatMessageW limits the output buffer to 64 KiB.
  while (message.size() <= 65536 / sizeof(wchar_t)) {
    auto const n = FormatMessageW(
      FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
      nullptr,
      code,
      MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
      message.data(),
      static_cast<DWORD>(message.size()),
      nullptr
    );
    if (n) {
      message.resize(n);
      return message;
    }
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER) break;
    message.resize(message.size() * 2);
  }
  return std::to_wstring(code);
}
}  // namespace engine::text
