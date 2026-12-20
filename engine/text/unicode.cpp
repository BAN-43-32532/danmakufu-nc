module;
#include <cstdlib>
#include <windows.h>
module dnc.engine.unicode;
import std;

namespace engine::text {
namespace {
static_assert(sizeof(wchar_t) == 2);
constexpr auto invalid = std::unexpected(error::invalid_stream);

[[nodiscard]] auto widen_with_flags(std::string_view text, unsigned page, DWORD flags) -> result<std::wstring> {
  if (text.empty()) return std::wstring{};
  if (text.size() > INT_MAX) return invalid;
  auto const count = MultiByteToWideChar(page, flags, text.data(), static_cast<int>(text.size()), nullptr, 0);
  if (count <= 0) return invalid;
  std::wstring result(static_cast<std::size_t>(count), L'\0');
  if (MultiByteToWideChar(page, flags, text.data(), static_cast<int>(text.size()), result.data(), count) != count)
    return invalid;
  return result;
}

[[nodiscard]] auto widen(std::string_view text, unsigned page) -> result<std::wstring> {
  return widen_with_flags(text, page, MB_ERR_INVALID_CHARS);
}

[[nodiscard]] auto valid(std::wstring_view text) noexcept -> bool {
  while (!text.empty())
    if (!scalar(take_point(text))) return false;
  return true;
}

[[nodiscard]] auto likely_le(std::string_view bytes) noexcept -> bool {
  if (bytes.size() < 4 || bytes.size() % 2 != 0) return false;
  auto const ascii_byte = [](unsigned char b) noexcept {
    return (b >= 32 && b <= 126) || b == '\t' || b == '\r' || b == '\n';
  };
  std::size_t high{}, low_zero{}, low_ascii{}, newlines{}, cjk{};
  for (std::size_t i = 0; i < bytes.size(); i += 2) {
    auto const lo   = static_cast<unsigned char>(bytes[i]);
    auto const hi   = static_cast<unsigned char>(bytes[i + 1]);
    auto const unit = static_cast<unsigned>(lo) | (static_cast<unsigned>(hi) << 8u);
    if (
      !unit
      || (unit < 0x20u && unit != '\t' && unit != '\r' && unit != '\n')
      || (unit >= 0x7fu && unit <= 0x9fu)
      || unit >= 0xfffeu
      || (unit >= 0xfdd0u && unit <= 0xfdefu)
    )
      return false;
    if (unit >= 0xd800u && unit <= 0xdbffu) {
      if (i + 2 >= bytes.size()) return false;
      auto const next_lo = static_cast<unsigned char>(bytes[i + 2]);
      auto const next_hi = static_cast<unsigned char>(bytes[i + 3]);
      auto const next    = static_cast<unsigned>(next_lo) | (static_cast<unsigned>(next_hi) << 8u);
      if (next < 0xdc00u || next > 0xdfffu) return false;
      i += 2;
      continue;
    }
    if (unit >= 0xdc00u && unit <= 0xdfffu) return false;
    if (hi == 0 && ascii_byte(lo)) {
      ++high;
      if (lo == '\n') ++newlines;
    }
    if (lo == 0) {
      ++low_zero;
      if (ascii_byte(hi)) ++low_ascii;
    }
    if (unit >= 0x3000u && unit <= 0x9fffu) ++cjk;
  }
  return (high >= 2 && (high > low_zero * 2 || (cjk > 0 && high > low_ascii))) || (newlines >= 1 && low_zero == 0);
}

[[nodiscard]] auto prefer_cp932(std::wstring_view utf8_wide) noexcept -> bool {
  bool non_ascii     = false;
  bool has_wide_utf8 = false;
  while (!utf8_wide.empty()) {
    auto const cp = take_point(utf8_wide);
    if (!scalar(cp)) return true;
    if (cp >= 0x80u) {
      non_ascii = true;
      if (cp <= 0x9fu) return true;
      if (cp >= 0x800u) has_wide_utf8 = true;
    }
  }
  return non_ascii && !has_wide_utf8;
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

auto truncate_points(std::wstring_view text, std::size_t max_points) -> std::wstring {
  std::wstring out;
  out.reserve(max_points > text.size() / 2 ? text.size() : max_points * 2);
  for (std::size_t count = 0; count < max_points && !text.empty(); ++count) append_point(out, take_point(text));
  return out;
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

namespace {
std::atomic<CodepagePreference> selected{CodepagePreference::automatic};
}

auto set_script_codepage(std::string_view name) noexcept -> void {
  using enum CodepagePreference;
  selected.store(name == "cp936" ? cp936 : name == "cp932" ? cp932 : automatic, std::memory_order_relaxed);
}

auto script_codepage() noexcept -> CodepagePreference {
  return selected.load(std::memory_order_relaxed);
}

auto decode_text(std::span<std::byte const> bytes, CodepagePreference pref) -> result<DecodedText> {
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
  if (wide) {
    if (!bom && pref != CodepagePreference::cp936 && prefer_cp932(*wide)) {
      if (auto sj = widen(data, 932)) return DecodedText{std::move(*sj), cp932};
    }
    return DecodedText{std::move(*wide), bom ? utf8_bom : utf8};
  }
  if (bom) return invalid;
  if (pref != CodepagePreference::cp936) {
    if (auto sj = widen(data, 932)) return DecodedText{std::move(*sj), cp932};
  }
  if (pref != CodepagePreference::cp932) {
    if (auto gbk = widen(data, 936)) return DecodedText{std::move(*gbk), cp936};
  }
  return invalid;
}

auto split_command_line(std::wstring_view cmd) -> std::optional<std::vector<std::wstring>> {
  std::vector<std::wstring> tokens;
  auto const space = [](wchar_t ch) noexcept { return ch == L' ' || ch == L'\t' || ch == L'\r' || ch == L'\n'; };
  for (std::size_t i = 0; i < cmd.size();) {
    while (i < cmd.size() && space(cmd[i])) ++i;
    if (i >= cmd.size()) break;
    std::wstring tok;
    bool         quoted = false;
    while (i < cmd.size() && (quoted || !space(cmd[i]))) {
      if (cmd[i] == L'"') {
        quoted = !quoted;
        ++i;
      } else {
        tok.push_back(cmd[i++]);
      }
    }
    if (quoted) return std::nullopt;
    tokens.push_back(std::move(tok));
  }
  return tokens;
}

auto from_codepage(std::string_view text, unsigned page) -> std::wstring {
  return widen_with_flags(text, page, 0).value_or(std::wstring{});
}

auto to_codepage(std::wstring_view text, unsigned page) -> std::string {
  if (text.empty() || text.size() > static_cast<std::size_t>(INT_MAX)) return {};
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

auto parse_bool_flag(std::string_view value) noexcept -> std::optional<bool> {
  if (value == "1" || value == "true") return true;
  if (value == "0" || value == "false") return false;
  return std::nullopt;
}

auto replace_all(ReplaceSpec const& spec) -> std::wstring {
  std::wstring result;
  std::size_t  pos_before = 0;
  std::size_t  pos        = spec.start;
  std::size_t  count      = 0;
  while ((pos = spec.source.find(spec.pattern, pos)) != std::wstring_view::npos) {
    result.append(spec.source.substr(pos_before, pos - pos_before));
    result.append(spec.replacement);
    pos       += spec.pattern.size();
    pos_before = pos;
    if (++count >= spec.limit) break;
  }
  result.append(spec.source.substr(pos_before));
  return result;
}

auto trim_legacy_wide(std::wstring_view text) -> std::wstring {
  if (text.empty()) return {};
  auto const     size = static_cast<std::ptrdiff_t>(text.size());
  std::ptrdiff_t left = 0;
  while (left < size && (text[static_cast<std::size_t>(left)] == 0x20 || text[static_cast<std::size_t>(left)] == 0x09))
    ++left;
  std::ptrdiff_t right = size - 1;
  while (right >= 0) {
    wchar_t const ch = text[static_cast<std::size_t>(right)];
    if (ch != 0x20 && ch != 0x09 && ch != 0x0 && ch != L'\r' && ch != L'\n') {
      ++right;
      break;
    }
    --right;
  }
  if (left <= right)
    return std::wstring(text.substr(static_cast<std::size_t>(left), static_cast<std::size_t>(right - left)));
  return std::wstring(text);
}

auto parse_timed_tokens(std::string_view text) -> std::optional<std::vector<TimedToken>> {
  auto is_space = [](char ch) noexcept {
    return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == '\v' || ch == '\f';
  };
  auto next_word = [&](std::size_t& cursor) -> std::string_view {
    while (cursor < text.size() && is_space(text[cursor])) ++cursor;
    std::size_t const start = cursor;
    while (cursor < text.size() && !is_space(text[cursor])) ++cursor;
    return text.substr(start, cursor - start);
  };
  std::vector<TimedToken> out;
  std::size_t             cursor = 0;
  while (true) {
    auto const frame_word = next_word(cursor);
    if (frame_word.empty()) break;
    int frame{};
    auto const [ptr, ec] = std::from_chars(frame_word.data(), frame_word.data() + frame_word.size(), frame);
    if (ec != std::errc{} || ptr != frame_word.data() + frame_word.size()) return std::nullopt;
    auto const token_word = next_word(cursor);
    if (token_word.empty()) return std::nullopt;
    out.push_back({frame, std::string(token_word)});
  }
  return out;
}
}  // namespace engine::text
