#include <cstdio>
#include <version>
#include <windows.h>
import std;
import dnc.test.fixture;
import dnc.engine.core.type;
import dnc.engine.core.log;
import dnc.engine.graphics.overlay;
import dnc.engine.session.presentation;
import dnc.engine.core.diag;
import dnc.engine.asset.unicode;

namespace {
void check(bool ok, std::source_location location = std::source_location::current()) {
  if (!ok) {
    std::print(stderr, "log check failed on line {:d}\n", location.line());
    std::abort();
  }
}

auto read(std::filesystem::path const& path) -> std::string {
  auto const bytes = test_files::read(path);
  check(bytes.starts_with("\xef\xbb\xbf"));
  return bytes.substr(3);
}

void test_surrogate_sanitization(std::filesystem::path const& root) {
  auto const path   = root / "surrogate.log";
  auto const backup = path.wstring() + L"_";
  std::filesystem::remove(path);
  std::filesystem::remove(backup);
  {
    engine::log::FileLog log;
    check(log.open(path).has_value());
    std::wstring high(1, wchar_t{0xD800});
    std::wstring low(1, wchar_t{0xDC00});
    std::wstring mixed = std::wstring(L"pre") + wchar_t{0xD800} + L"mid" + wchar_t{0xDC00} + L"🌟";
    log.write_wide(high);
    log.write_wide(low);
    log.write_wide(mixed);
    log.write("after_surrogate");
    check(log.flush().has_value());
    log.close();
  }
  auto const bytes = read(path);
  check(bytes.find("\xef\xbf\xbd") != std::string::npos);
  check(bytes.find("pre\xef\xbf\xbdmid\xef\xbf\xbd🌟\r\n") != std::string::npos);
  check(bytes.ends_with(" after_surrogate\r\n"));
  std::filesystem::remove(path);
  std::filesystem::remove(backup);
}

void test_rotation_fallback(std::filesystem::path const& root) {
  auto const path   = root / "fallback.log";
  auto const backup = path.wstring() + L"_";
  std::filesystem::remove(path);
  std::filesystem::remove(backup);
  {
    engine::log::FileLog log;
    check(log.open(path, 16).has_value());
    HANDLE lock = CreateFileW(
      backup.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr
    );
    check(lock != INVALID_HANDLE_VALUE);
    log.write("fallback_one");
    log.write("fallback_two");
    check(log.flush().has_value());
    CloseHandle(lock);
    auto const appended = read(path);
    check(appended.find(" fallback_one\r\n") != std::string::npos);
    check(appended.find(" fallback_two\r\n") != std::string::npos);
    log.write("rotated_after_unlock");
    check(log.flush().has_value());
    log.set_limit(4096);
    log.write("post_rotate_line");
    check(log.flush().has_value());
    log.close();
  }
  auto const rotated = read(backup);
  auto const current = read(path);
  check(rotated.find(" fallback_two\r\n") != std::string::npos);
  check(rotated.ends_with(" rotated_after_unlock\r\n"));
  check(current.ends_with(" post_rotate_line\r\n"));
  std::filesystem::remove(path);
  std::filesystem::remove(backup);
}

void test_concurrent_flush_close(std::filesystem::path const& root) {
  auto const path   = root / "concurrent.log";
  auto const backup = path.wstring() + L"_";
  std::filesystem::remove(path);
  std::filesystem::remove(backup);
  for (int iter = 0; iter < 16; ++iter) {
    engine::log::FileLog log;
    check(log.open(path).has_value());
    std::atomic<bool> stop{false};
    std::barrier      start(4);
    std::jthread      writer([&] {
      start.arrive_and_wait();
      for (int i = 0; !stop.load(std::memory_order_acquire) && i < 200; ++i) log.write("line");
    });
    auto              flusher = [&] {
      start.arrive_and_wait();
      while (!stop.load(std::memory_order_acquire)) {
        auto const r = log.flush();
        check(r.has_value() || r.error() == engine::error::invalid_handle);
      }
    };
    std::jthread f1(flusher), f2(flusher);
    start.arrive_and_wait();
    std::this_thread::yield();
    log.close();
    auto const closed_flush = log.flush();
    check(!closed_flush && closed_flush.error() == engine::error::invalid_handle);
    stop.store(true, std::memory_order_release);
  }
  std::filesystem::remove(path);
  std::filesystem::remove(backup);
}

void test_records(std::filesystem::path const& root) {
  using namespace engine::log;
  auto                path = root / "日志.log";
  std::vector<Record> records;
  auto const          caller = std::this_thread::get_id();
  {
    FileLog  first, second;
    unsigned visits{};
    first.add_sink([&](Record const&) {
      if (++visits <= 2) second.write("forwarded");
    });
    second.add_sink([&](Record const&) {
      ++visits;
      first.write("recursive");
      check(!first.open(path));
    });
    first.write("initial");
    check(visits == 2 && !std::filesystem::exists(path));
  }
  FileLog log;
  check(log.open(path).has_value());
  SinkId   once{};
  unsigned calls{};
  once              = log.add_sink([&](Record const&) {
    ++calls;
    log.remove_sink(once);
  });
  auto     observer = log.add_sink([&](Record const& record) {
    check(caller != std::this_thread::get_id());
    records.push_back(record);
  });
  unsigned debug{};
  auto     id = log.add_sink([&](Record const&) { ++debug; }, Level::debug);
  log.write("filtered", Level::debug);
  log.write_wide(L"filtered wide", Level::debug);
  check(log.flush().has_value() && debug == 2 && records.empty() && !read(path).contains("filtered"));
  log.remove_sink(id);
  auto ts = local_timestamp(std::chrono::system_clock::time_point{} + std::chrono::milliseconds(42));
  check(ts.size() == 12 && ts[2] == ':' && ts[5] == ':' && ts.ends_with(".042"));
  log.set_min_level(Level::debug);
  log.write("trace", Level::debug);
  log.set_min_level(Level::warn);
  log.write("filtered");
  for (int i = 0; i < 4; ++i) log.write("重复", Level::warn, "缓存");
  check(log.flush().has_value());
  check(calls == 1 && records.size() == 3 && records[0].level == Level::debug);
  check(records[1].message == "重复" && records[2].message == "[repeated 3 times]");
  check(records[2].level == Level::warn && records[2].channel == "缓存");
  check(read(path).ends_with("[WARN][缓存] [repeated 3 times]\r\n"));
  log.write("重复", Level::warn, "缓存");
  log.write("重复", Level::warn, "io");
  log.write("重复", Level::error, "io");
  log.write(
    "a\xff"
    "b\xc0\x80\xed\xa0\x80\xf4\x90\x80\x80尾\xe2\x82",
    Level::error,
    "bad\x80"
  );
  check(log.flush().has_value());
  check(records.size() == 7 && records[6].channel == "bad�");
  log.remove_sink(observer);
  {
    std::jthread change([&] {
      for (int i = 0; i < 500; ++i) log.remove_sink(log.add_sink([](Record const&) {}));
    });
    for (int i = 0; i < 500; ++i) log.write(std::to_string(i), Level::error);
  }
  log.close();
  auto bytes = read(path);
  check(records.size() == 7 && calls == 1 && engine::text::from_utf8(bytes).has_value());
  check(!bytes.contains("filtered") && bytes.contains("[DEBUG] trace\r\n"));
  check(bytes.contains("[WARN][io] 重复\r\n") && bytes.contains("[ERROR][io] 重复\r\n"));
  check(bytes.contains("[ERROR][bad�] a�b") && bytes.contains("尾�\r\n"));
}

void test_default_rotation(std::filesystem::path const& root) {
  auto path   = root / "rotate.log";
  auto backup = root / "rotate.log_";
  test_files::write(path, std::string_view("\xff\xfeX\0", 4));
  engine::log::FileLog log;
  check(log.open(path).has_value());
  log.write("fresh");
  log.close();
  check(std::filesystem::file_size(backup) == 4 && read(path).ends_with(" fresh\r\n"));
  constexpr auto limit = 10ULL * 1024 * 1024;
  std::filesystem::resize_file(path, limit - 64);
  check(log.open(path).has_value());
  log.write("first");
  check(log.flush().has_value());
  check(read(path).ends_with(" first\r\n"));
  log.write("cross");
  log.write("new file");
  log.close();
  check(std::filesystem::file_size(backup) > limit && read(path).ends_with(" new file\r\n"));
}

void test_diagnostics() {
  using namespace engine::diag;
  PrecompileSummary input{1, 2, 3, 4, 5, 6, 7, 8, {}};
  auto              summary = format_summary_line(input);
  check(summary == "precompile scripts=1 shaders=2 fragments=3 warnings=4 traces=6 compiled=7 loaded=8 failures=5");
  auto parsed = parse_summary_line(summary + "\r");
  check(parsed && format_summary_line(*parsed) == summary && parsed->errors == 5);
  auto prefix = summary.substr(0, summary.size() - 1);
  for (std::string_view suffix: {"", "-1", "+1", "4294967296", "1 x", "2\n"})
    check(!parse_summary_line(prefix + std::string(suffix)));
  check(!parse_summary_line("") && !parse_summary_line(summary.substr(1)));
  for (auto severity: {Severity::info, Severity::warning, Severity::error}) {
    Diagnostic d{severity, R"(C:\测试\file name.dnh)", 42, "script", "line1\r\nline2 | text"};
    auto       line   = format_diagnostic_line(d);
    auto       result = parse_diagnostic_line(line + "\r");
    check(result && result->severity == severity && result->code == d.code && result->line == 42);
    check(
      result->path == d.path && result->message == "line1  line2 | text" && format_diagnostic_line(*result) == line
    );
  }
  check(!parse_diagnostic_line("precompile error: a | x") && !parse_diagnostic_line("precompile error: a |  | x"));
  check(!parse_diagnostic_line("precompile warning: a | x | a\nb") && !parse_diagnostic_line("bad: a | x | y"));
  check(!parse_diagnostic_line("precompile error: a:4294967296 | x | y"));
  check(classify_script(L"// @Initialize\n/* #東方弾幕風[Package] */ \"@MainLoop\"") == Entry::fragment);
  check(classify_script(L"@Loading{}") == Entry::draft);
  check(classify_script(L"#東方弾幕風[Player]") == Entry::declared);
  check(classify_script(L"@Initialize{} #TouhouDanmakufu[Package]") == Entry::declared);
}
}  // namespace

int main() {
  auto path   = std::filesystem::current_path()
              / ("async-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".log");
  auto backup = path.wstring() + L"_";
  constexpr int total = 20000;
  {
    engine::log::FileLog log;
    check(log.open(path).has_value());
    auto start = std::chrono::steady_clock::now();
    {
      std::vector<std::jthread> writers;
      for (int i = 0; i < 4; ++i)
        writers.emplace_back([&, i] {
          for (int j = i; j < total; j += 4) log.write("中文日本語𠀋🌟" + std::to_string(j));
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
      constexpr std::string_view prefix = "[INFO] 中文日本語𠀋🌟";
      check(line.starts_with(prefix));
      line.remove_prefix(prefix.size());
      int id{};
      auto [ptr, ec] = std::from_chars(line.begin(), line.end(), id);
      check(ec == std::errc{} && ptr == line.end() && id >= 0 && id < total && !seen[id]);
      seen[id] = true;
    }
    check(std::ranges::all_of(seen, [](bool b) { return b; }));
    std::print(
      "writers=4 lines={:d} enqueue_ms={:.3f}\n", total, std::chrono::duration<double, std::milli>(elapsed).count()
    );
    log.set_limit(bytes.size() + 3);
    log.write("rotate");
    log.write("next");
    log.close();
    check(read(backup).ends_with(" rotate\r\n") && read(path).ends_with(" next\r\n"));
    check(log.open(path).has_value());
    for (int i = 0; i < total; ++i) log.write("閉じる🌟");
  }
  auto bytes = read(path);
  check(std::ranges::count(bytes, '\n') == 41 && bytes.ends_with(" [repeated 980 times]\r\n"));
  check(bytes.contains(" 閉じる🌟\r\n") && bytes.contains(" [repeated 1000 times]\r\n"));
  std::filesystem::remove(path);
  std::filesystem::remove(backup);

  auto const temp_dir = std::filesystem::current_path() / ("log_reg_" + std::to_string(GetCurrentProcessId()));
  std::filesystem::create_directories(temp_dir);
  {
    using namespace engine::log;
    constexpr auto root = R"(C:\Games\Dnc\)";
    check(
      sanitize_path({.path = R"(c:\GAMES\dnc\assets\..\script\Package.dnh)", .root = root}) == "script/Package.dnh"
    );
    check(sanitize_path({.path = R"(script\old\..\main.dnh)", .root = root}) == "script/main.dnh");
    check(sanitize_path({.path = "C:/Games/dnc2/secret/font.ttf", .root = root}) == "<external>/font.ttf");
    check(sanitize_path({.path = "C:/Games/dnc/../user/foo", .root = root}) == "<external>/foo");
    check(sanitize_path({.path = R"(\\server\share\User\音.wav)", .root = root}) == "<external>/音.wav");
    check(sanitize_path({.path = "D:/Users/name/", .root = root}) == "<external>");
    check(sanitize_path({.path = R"(\\server\share)", .root = root}) == "<external>");
    check(sanitize_path({.path = "c:/é/音.wav", .root = "C:/É"}) == "音.wav");
    check(sanitize_message(R"(File [D:\Users\a b\file] [C:\Games\dnc\s\p])", root) == "File [<external>/file] [s/p]");
    check(
      sanitize_message("https://example.com/a/b http://localhost/p", root)
      == "https://example.com/a/b http://localhost/p"
    );
    check(sanitize_message("路径 C:/Games/Dnc/脚本.dnh", "C:/Games/Dnc") == "路径 脚本.dnh");
    FileLog file;
    auto    startup_path = temp_dir / "startup.log";
    check(bool(file.open(startup_path)));
    auto utf8_path = engine::text::to_utf8((temp_dir / "日志.log").native());
    check(bool(utf8_path));
    FileLog utf8_file;
    check(bool(utf8_file.open(*utf8_path)));
    utf8_file.close();
    std::filesystem::remove(temp_dir / L"日志.log");
    for (auto mode: engine::presentation::game_modes) {
      auto effective = engine::presentation::parse_game_mode(mode == "auto" ? "zlabel" : mode);
      engine::overlay::startup(file, "test", {.package = {}, .root = {}, .codepage = {}, .effective_game_mode = effective},
                               {{"game_mode", std::string(mode)}});
    }
    check(bool(file.flush()));
    std::shared_ptr<Ring> ring = std::make_unique<Ring>();
    file.add_sink([ring](Record const& r) { ring->push(r); });
    engine::overlay::startup(
      file,
      fingerprint("1.2.3", "abcdef0-dirty", "Release"),
      {.width         = 640,
       .height        = 480,
       .window_width  = 960,
       .window_height = 720,
       .package       = "C:/Games/dnc/package.dnh",
       .root          = "C:/Games/Dnc/",
       .headless      = true,
       .codepage      = {}},
      {{"game_mode", "ph3"}}
    );
    file.write("原文 C:/Users/x/sample", Level::info, "script");
    check(bool(file.flush()));
    auto lines = read(startup_path);
    check(lines.contains("[INFO][app] Danmakufu: New Classic 1.2.3 (abcdef0-dirty, Release)"));
    check(lines.contains("[INFO][config] screen_mode=window logical_size=640x480 window_size=960x720 fps_mode=normal"));
    check(lines.contains("package_script=[package.dnh]") && lines.contains("[INFO][config] backend=auto gpu=auto"));
    for (auto mode: engine::presentation::game_modes)
      check(lines.contains(std::format(" game_mode={} effective_game_mode={} ", mode, mode == "auto" ? "zlabel" : mode)));
    check(lines.contains("[INFO][script] 原文 C:/Users/x/sample"));
    std::uint64_t cursor = 0;
    {
      std::jthread producer([&] {
        for (unsigned i = 0; i < Ring::capacity * 2; ++i) file.write(std::to_string(i));
      });
      for (int i = 0; i < 500; ++i)
        cursor = ring->read(cursor, [&](auto seq, auto const& r) { check(seq >= cursor && !r.message.empty()); });
    }
    check(bool(file.flush()));
    unsigned seen{};
    auto     last = ring->read(0, [&](auto seq, auto const& r) {
      check(seq == 5 + Ring::capacity + seen && r.message == std::to_string(Ring::capacity + seen));
      ++seen;
    });
    check(seen == Ring::capacity && last == 5 + 2 * Ring::capacity);
  }
  test_records(temp_dir);
  test_default_rotation(temp_dir);
  test_diagnostics();
  test_surrogate_sanitization(temp_dir);
  test_rotation_fallback(temp_dir);
  test_concurrent_flush_close(temp_dir);
  std::filesystem::remove_all(temp_dir);
}
