#include <cstddef>
#if defined(_WIN32)
#  include <windows.h>
#endif
#include <commctrl.h>
#include <cstdio>
#include <cstdlib>
#include <tlhelp32.h>
import std;
import dnc.engine.platform;
import dnc.test.fixture;
import dnc.engine.platform.update;
import dnc.engine.session.presentation;

namespace {
using namespace engine::update;

void check(bool ok, std::source_location where = std::source_location::current()) {
  if (ok) return;
  std::print(stderr, "update check failed at {:d}\n", where.line());
  std::exit(1);
}

auto read(Path const& file) -> std::string { return test_files::read(file); }

void write(Path const& file, std::string_view bytes) { test_files::write(file, bytes); }

void versions() {
  static_assert(newer({.candidate = "1.10.0", .current = "1.9.999"}));
  check(current_version() == "0.1.3");
  check(version("1.10.0").has_value());
  check(newer({.candidate = "1.10.0", .current = "1.9.999"}));
  check(!newer({.candidate = "1.0.0", .current = "1.0.0"}));
  check(newer({.candidate = "99999999999999999999.0.1", .current = "9.0.0"}));
  for (auto bad:
       {"", "1.2", "1.2.3.", "1.02.3", "-1.2.3", "1..2", "1.2.a", "1.1.2 ", "1.2.3456789012345678901234567890123"})
    check(!version(bad));
  auto options = engine::presentation::default_options();
  check(!engine::presentation::valid_option("ignored_update_version", "bad"));
  int  saves{};
  auto save = [&] {
    ++saves;
    return true;
  };
  check(apply_choice(options, "0.2.0", {}, save) && !saves);
  check(apply_choice(options, "0.2.0", {Choice::skip, false}, save) && saves == 1);
  check(options.at("ignored_update_version") == "0.2.0" && options.at("auto_update") == "0");
  check(apply_choice(options, "0.3.0", {Choice::later, false}, save) && saves == 2);
  check(!enabled({}, true));  // CTest forces DNC_NO_UPDATE.
  _putenv_s("DNC_NO_UPDATE", "");
  check(enabled({}, true) && !enabled({}, false));
  for (std::string arg: {"--no-update", "--headless", "--frame-samples", "--precompile", "--warp-render"}) {
    std::array<std::string_view, 1> args{arg};
    check(!enabled(args, true));
  }
  _putenv_s("DNC_NO_UPDATE", "1");
  check(!GetModuleHandleW(L"winhttp.dll"));
}

struct Counts {
  DWORD handles{}, threads{};
};

Counts resources() {
  Counts counts;
  check(GetProcessHandleCount(GetCurrentProcess(), &counts.handles));
  auto snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
  check(snapshot != INVALID_HANDLE_VALUE);
  THREADENTRY32 entry{};
  entry.dwSize = sizeof(entry);
  check(Thread32First(snapshot, &entry));
  do {
    if (entry.th32OwnerProcessID == GetCurrentProcessId()) ++counts.threads;
  } while (Thread32Next(snapshot, &entry));
  CloseHandle(snapshot);
  return counts;
}

void network(std::string base, std::string key) {
  auto endpoint = [&](std::string_view path) { return base + "/" + std::string(path) + "/manifest.json"; };
  auto source   = endpoint("ok");
  auto body = read("manifest.json"), sig = read("manifest.sig");
  check(verify(body, sig, key) && !verify(body + " ", sig, key));
  sig[0] ^= 1;
  check(!verify(body, sig, key) && !verify(body, sig.substr(1), key));
  auto parsed = parse(body, source);
  check(
    parsed && parsed->has_target() && parsed->notes[1] == "新版本" && parsed->config.url == base + "/ok/dnc_config.exe"
  );
  auto manual =
    parse(R"({"version":"0.2.0","archive":"dnc_v0.2.0.zip","platforms":["windows"],"notes_zh":"新版本"})", source);
  check(manual && !manual->has_target() && manual->tag == "0.2.0" && manual->notes[1] == "新版本");
  auto extra = parse("{\"unknown\":0," + body.substr(1), source);
  check(extra && extra->has_target() && extra->tag == parsed->tag);
  for (auto bad:
       {body + "x",
        body + std::string(65536, ' '),
        body.substr(1),
        std::string("{}"),
        "{\"version\":\"1.0.0\"," + body.substr(1),
        std::string(R"({"version":"0.2.0","dnc_file":"dnc.exe"})"),
        std::string(R"({"version":"0.2.0","bad":invalid})")})
    check(!parse(bad, source));
  for (auto path: {"../file.exe", "https://elsewhere.invalid/dnc.exe", "/absolute", "a\\\\b"}) {
    auto copy = body;
    copy.replace(body.find("dnc.exe"), 7, path);
    check(!parse(copy, source));
  }
  auto race = [&](bool reverse) {
    auto slow    = endpoint("slow");
    auto fast    = endpoint("fast");
    auto start   = std::chrono::steady_clock::now();
    auto winner  = probe(reverse ? fast + ";" + slow : slow + ";" + fast, key);
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start);
    std::print("fast source {:d}: {:d} ms\n", reverse ? 1 : 2, static_cast<long long>(elapsed.count()));
    check(winner && winner->game.url == base + "/fast/dnc.exe" && elapsed.count() < 800);
    return winner;
  };
  auto release = race(false);
  race(true);
  Sleep(150);
  auto before = resources();
  for (int n = 0; n < 8; ++n) race(n % 2 != 0);
  // WinHTTP maintains a shared callback pool. Check the settled counts, after warm-up.
  Sleep(250);
  auto after = resources();
  std::print(
    "warm handles {:d} -> {:d} threads {:d} -> {:d}\n", before.handles, after.handles, before.threads, after.threads
  );
  check(after.handles <= before.handles + 2 && after.threads <= before.threads + 1);
  check(probe(endpoint("bad") + ";" + source, key).has_value());
  check(!probe(endpoint("bad") + ";" + endpoint("missing"), key));
  check(!probe(endpoint("missing") + ";" + endpoint("none"), key));
  std::puts("loopback: failed, delayed and invalid-signature sources handled");

  Path root = Path("game"), stage = "stage";
  check(std::filesystem::create_directory(stage));
  for (bool primary: {false, true})
    for (bool secondary: {false, true}) {
      auto result = probe(endpoint(primary ? "ok" : "missing") + ";" + endpoint(secondary ? "alternate" : "none"), key);
      check(bool(result) == (primary || secondary));
      if (!result) continue;
      if (!primary || !secondary) check(result->game.url == base + (primary ? "/ok/dnc.exe" : "/alternate/dnc.exe"));
      auto folder = stage / std::format("{}-{}", primary, secondary);
      check(std::filesystem::create_directory(folder));
      Progress progress{};
      check(download(folder, *result, progress));
      check(read(folder / "dnc.exe") == "new game" && read(folder / "dnc_config.exe") == "new config");
    }
  auto game = root / "dnc.exe", config = root / "dnc_config.exe";
  auto original = read(game);
  check(!original.empty() && !repair(root, *release) && !std::filesystem::exists(config));
  auto same = probe(endpoint("same"), key);
  check(same && repair(root, *same) && read(config) == "new config");
  write(config, "old config");
  check(!repair(root, *same) && read(config) == "old config");
  for (auto fault: {"corrupt", "short", "long", "cancel"}) {
    auto pair = endpoint(fault);
    if (pair == endpoint("cancel")) pair += ";" + endpoint("backup");
    auto test = probe(pair, key);
    check(test.has_value());
    Progress     progress;
    std::jthread cancel;
    if (test->tag == "0.3.0")
      cancel = std::jthread([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        progress.cancel.request_stop();
      });
    check(!download(stage, *test, progress));
    check(read(game) == original && read(config) == "old config");
    std::filesystem::remove(stage / "dnc.exe");
    std::filesystem::remove(stage / "dnc_config.exe");
  }
  auto interrupted = probe(endpoint("disconnect") + ";" + endpoint("mirror"), key);
  check(interrupted && interrupted->game.url == base + "/disconnect/dnc.exe");
  Progress retry;
  check(
    download(stage, *interrupted, retry) && retry.bytes.load() == interrupted->game.size + interrupted->config.size
  );
  std::puts("loopback: interrupted downloads of both assets recovered on mirror");
  check(read(stage / "dnc.exe") == "new game" && read(stage / "dnc_config.exe") == "new config");
  std::filesystem::remove(stage / "dnc.exe");
  std::filesystem::remove(stage / "dnc_config.exe");
  auto receive = [&] {
    Progress progress;
    check(download(stage, *release, progress));
    check(progress.bytes.load() == release->game.size + release->config.size);
  };
  receive();
  struct RestartTest {
    engine::platform::SingleInstance lock{};
    std::string directory;
    std::filesystem::path config;
    int calls{};
  } state{.directory = root.string(), .config = config};
  check(state.lock.acquire("dnc_update_test", state.directory));
  RestartHooks hooks{
    .context = &state,
    .before_restart = [](void* ptr) {
      auto& test = *static_cast<RestartTest*>(ptr);
      check(test.lock.locked());
      test.lock.release();
      ++test.calls;
    },
    .after_restart_failure = [](void* ptr) {
      auto& test = *static_cast<RestartTest*>(ptr);
      check(read(test.config) == "old config");
      check(test.lock.acquire("dnc_update_test", test.directory));
      ++test.calls;
    }
  };
  auto launch = [&](bool success) {
    engine::platform::SingleInstance replacement;
    check(replacement.acquire("dnc_update_test", state.directory));
    return success;
  };
  check(!install(root, stage, false, [&] { return launch(false); }, hooks));
  check(state.calls == 2 && state.lock.locked());
  check(read(game) == original && read(config) == "old config");
  receive();
  check(install(root, stage, false, [&] { return launch(true); }, hooks));
  check(state.calls == 3 && !state.lock.locked());
  check(read(game) == "new game" && read(config) == "new config" && read(root / "dnc.exe.old") == original);
  check(read(root / "dnc_config.exe.old") == "old config");
  cleanup(root);
  check(!std::filesystem::exists(root / "dnc_config.exe.old"));
  std::filesystem::remove(game);
  write(game, "second game");
  receive();
  check(install(root, stage, true, [] { return true; }));
  check(read(root / "dnc v0.1.3.exe") == "second game" && read(root / "dnc_config v0.1.3.exe") == "new config");
  std::puts("loopback: strict sizes, hash, cancellation, exact repair, rollback, running image, backups passed");
}

void dialogs() {
  auto     thread = GetCurrentThreadId();
  Manifest manual_release;
  manual_release.tag   = "0.2.0";
  manual_release.notes = {"Notes", "说明", "説明"};
  for (int language = 0; language < 3; ++language) {
    std::jthread drive([thread] {
      for (int i = 0; i < 100; ++i) {
        Sleep(50);
        HWND found{};
        EnumThreadWindows(thread, [](HWND h, LPARAM p) -> BOOL {
          if (!IsWindowVisible(h)) return TRUE;
          *reinterpret_cast<HWND*>(p) = h;
          return FALSE;
        }, reinterpret_cast<LPARAM>(&found));
        if (!found) continue;
        auto box = GetDlgItem(found, 104);
        check(box && SendMessageW(box, BM_GETCHECK, 0, 0) == BST_CHECKED);
        SendMessageW(box, BM_CLICK, 0, 0);
        SendMessageW(found, TDM_CLICK_VERIFICATION, FALSE, FALSE);
        SendMessageW(found, TDM_CLICK_BUTTON, 102, 0);
        return;
      }
      check(false);
    });
    Manifest     m = manual_release;
    m.game.url     = "https://example.invalid/dnc.exe";
    m.config.url   = "https://example.invalid/dnc_config.exe";
    auto choice    = prompt(nullptr, m, language);
    check(!choice.automatic && !choice.keep && choice.action == Choice::skip);
  }
  for (int language = 0; language < 3; ++language) {
    std::jthread drive([thread] {
      for (int i = 0; i < 100; ++i) {
        Sleep(50);
        HWND found{};
        EnumThreadWindows(thread, [](HWND h, LPARAM p) -> BOOL {
          if (!IsWindowVisible(h)) return TRUE;
          *reinterpret_cast<HWND*>(p) = h;
          return FALSE;
        }, reinterpret_cast<LPARAM>(&found));
        if (!found) continue;
        SendMessageW(found, TDM_CLICK_BUTTON, IDOK, 0);
        return;
      }
      check(false);
    });
    prompt_manual(nullptr, manual_release, language);
  }
  std::puts("TaskDialog: three languages, checkboxes, and manual-download dialog passed");
}
}  // namespace

int main(int argc, char** argv) {
  auto arguments = engine::platform::normalize_arguments(argc, argv);
  if (arguments.size() == 2 && arguments[1] == "--isolated-dialog-test") {
    dialogs();
    return 0;
  }
  check(arguments.size() == 3 && arguments[1].starts_with("http://127.0.0.1:"));
  auto lang = engine::platform::default_ui_language();
  auto id = PRIMARYLANGID(GetUserDefaultUILanguage());
  check(lang == (id == LANG_CHINESE ? "zh-CN" : id == LANG_JAPANESE ? "ja" : "en"));
  // GDI can cache a deleted font handle. Verify ownership and bounded live GDI resources.
  auto const before = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
  for (unsigned dpi: {96u, 144u, 192u}) {
    std::vector<std::shared_ptr<void>> batch;
    for (unsigned i{}; i < 64; ++i) batch.emplace_back(message_font(dpi + i));
    auto font = message_font(dpi);
    auto handle = font.get();
    check(handle && GetObjectType(handle) == OBJ_FONT);
    std::weak_ptr released{font};
    font.reset();
    check(released.expired());
    batch.clear();
    GdiFlush();
    check(GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS) <= before + 8);
  }
  check(format_transfer_progress({}) == "0.00 / 0.00 MB (0%)");
  check(format_transfer_progress({.bytes = 3586129, .total = 11827937}) == "3.42 / 11.28 MB (30%)");
  check(format_transfer_progress({.bytes = 5, .total = 4, .bytes_per_sec = 1024.}).ends_with("(100%)  1.00 KB/s"));
  check(format_transfer_progress({.bytes_per_sec = 1048576.}).ends_with("1.00 MB/s"));
  for (int language{}; language < 3; ++language) {
    auto const manual = manual_download_text(language);
    auto const github = manual.find("https://github.com/BAN-43-32532/danmakufu-nc/releases/latest");
    auto const lenen  = manual.find("https://lenen.vip/dnc");
    check(github != std::string_view::npos && lenen != std::string_view::npos && github < lenen);
  }
  SpeedTracker speed{};
  auto start = std::chrono::steady_clock::time_point{};
  auto at = [&](int ms) { return start + std::chrono::milliseconds{ms}; };
  check(!speed.sample(0, start) && !speed.sample(400, at(400)));
  check(speed.sample(500, at(500)) == 1000.);
  check(speed.sample(1200, at(1200)) == 1000.);
  check(!speed.sample(0, at(1300)) && !speed.sample(10, at(2400)));
  versions();
  network(std::string(arguments[1]), std::string(arguments[2]));
}
