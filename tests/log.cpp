#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>
import dnh.engine.core.types;
import dnh.engine.log;

namespace {
void check(bool ok) {
  if (!ok) std::abort();
}

auto read(std::filesystem::path const& path) -> std::string {
  std::ifstream file(path, std::ios::binary);
  std::string   bytes{std::istreambuf_iterator<char>(file), {}};
  check(bytes.starts_with("\xef\xbb\xbf"));
  return bytes.substr(3);
}
}  // namespace

int main() {
  auto path   = std::filesystem::current_path()
              / ("async-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".log");
  auto backup = path.wstring() + L"_";
  constexpr int total = 20000;
  {
    engine::log::FileLog log;
    check(log.open(path.wstring()).has_value());
    auto start = std::chrono::steady_clock::now();
    {
      std::vector<std::jthread> writers;
      for (int i = 0; i < 4; ++i)
        writers.emplace_back([&, i] {
          for (int j = i; j < total; j += 4) log.write(L"中文日本語𠀋🌟" + std::to_wstring(j));
        });
    }
    auto elapsed = std::chrono::steady_clock::now() - start;
    check(log.flush().has_value());
    auto              bytes = read(path);
    std::vector<bool> seen(total);
    std::string_view  rest(bytes);
    while (!rest.empty()) {
      auto end = rest.find("\r\n");
      check(end != rest.npos && end > 24);
      auto line = rest.substr(0, end);
      rest.remove_prefix(end + 2);
      std::string stamp(line.substr(0, 24));
      for (auto& c: stamp)
        if (c >= '0' && c <= '9') c = '0';
      check(stamp == "0000/00/00 00:00:00.000 ");
      line.remove_prefix(24);
      constexpr std::string_view prefix = "中文日本語𠀋🌟";
      check(line.starts_with(prefix));
      line.remove_prefix(prefix.size());
      int id{};
      auto [ptr, ec] = std::from_chars(line.begin(), line.end(), id);
      check(ec == std::errc{} && ptr == line.end() && id >= 0 && id < total && !seen[id]);
      seen[id] = true;
    }
    check(std::ranges::all_of(seen, [](bool b) { return b; }));
    std::printf(
      "writers=4 lines=%d enqueue_ms=%.3f\n", total, std::chrono::duration<double, std::milli>(elapsed).count()
    );
    log.set_limit(bytes.size() + 3);
    log.write(L"rotate");
    log.write(L"next");
    log.close();
    check(read(backup).ends_with(" rotate\r\n") && read(path).ends_with(" next\r\n"));
    check(log.open(path.wstring()).has_value());
    for (int i = 0; i < total; ++i) log.write(L"閉じる🌟");
  }
  auto bytes = read(path);
  check(std::ranges::count(bytes, '\n') == total + 1 && bytes.ends_with(" 閉じる🌟\r\n"));
  std::filesystem::remove(path);
  std::filesystem::remove(backup);
}
