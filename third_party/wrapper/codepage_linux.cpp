module;
#include <cerrno>
#include <iconv.h>
module dnc.vendor.codepage;
import std;

namespace engine::codepage {
auto convert(std::string_view bytes, unsigned page, bool decode, bool replace) -> std::optional<std::string> {
  if (page != 932 && page != 936) return {};
  auto const encoding = page == 932 ? "CP932" : "GBK";
  auto const state    = ::iconv_open(decode ? "UTF-8" : encoding, decode ? encoding : "UTF-8");
  if (state == reinterpret_cast<iconv_t>(-1)) return {};
  auto                   left   = bytes.size();
  auto*                  source = const_cast<char*>(bytes.data());
  std::string            result;
  std::array<char, 4096> buffer{};
  while (left) {
    auto       room  = buffer.size();
    auto*      out   = buffer.data();
    auto const count = ::iconv(state, &source, &left, &out, &room);
    int const  issue = count == std::string::npos ? errno : 0;
    result.append(buffer.data(), buffer.size() - room);
    if (!issue || (issue == E2BIG && room != buffer.size())) continue;
    if (!replace || !left || (issue != EILSEQ && issue != EINVAL)) break;
    result += decode ? "\xef\xbf\xbd" : "?";
    do {
      ++source;
      --left;
    } while (!decode && left && (static_cast<unsigned char>(*source) & 0xc0u) == 0x80u);
  }
  ::iconv_close(state);
  if (left) return {};
  return result;
}
}  // namespace engine::codepage
