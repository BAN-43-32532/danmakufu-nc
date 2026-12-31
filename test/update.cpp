#include <cstddef>
#if defined(_WIN32)
#  include <windows.h>
#endif
#include <commctrl.h>
#include <cstdlib>
#include <tlhelp32.h>
import std;
import dnc.engine.platform;
import dnc.test.fixture;
import dnc.engine.platform.update;
import dnc.engine.session.presentation;

namespace chrono = std::chrono;
namespace fs     = std::filesystem;

namespace {
using namespace engine::update;

void check(bool ok, std::source_location where = std::source_location::current()) {
  if (ok) return;
  std::print(std::cerr, "update check failed at {:d}\n", where.line());
  std::terminate();
}

auto read(Path const& file) -> std::string { return test_files::read(file); }

void write(Path const& file, std::string_view bytes) { test_files::write(file, bytes); }

void versions() {
  static_assert(newer({.candidate = "1.10.0", .current = "1.9.999"}));
  static_assert(newer({.candidate = "0.2.0", .current = "0.2.0", .candidate_revision = 1, .current_revision = 0}));
  static_assert(!newer({.candidate = "0.2.0", .current = "0.2.0", .candidate_revision = 1, .current_revision = 1}));
  static_assert(newer({.candidate = "0.2.1", .current = "0.2.0", .candidate_revision = 0, .current_revision = 99}));
  static_assert(!newer({.candidate = "0.2.0", .current = "0.2.1", .candidate_revision = 99, .current_revision = 0}));
  static_assert(parse_release_key("0.2.1+3").has_value() && parse_release_key("0.2.1+3")->revision == 3);
  static_assert(parse_release_key("0.2.1").has_value() && parse_release_key("0.2.1")->revision == 0);
  check(current_version() == "0.3.0");
  check(current_revision() == 1);
  check(format_release_key("0.2.0", 0) == "0.2.0");
  check(format_release_key("0.2.0", 2) == "0.2.0+2");
  for (auto bad_key: {"0.2.0+0", "0.2.0+01", "0.2.0+", "0.2.0+abc", "0.2.0+1000000000"})
    check(!parse_release_key(bad_key));
  check(engine::presentation::valid_option("ignored_update_version", "0.2.0+1"));
  check(!engine::presentation::valid_option("ignored_update_version", "0.2.0+0"));
  Manifest hotfix{};
  hotfix.tag      = current_version();
  hotfix.revision = current_revision() + 1;
  Manifest upgrade{};
  upgrade.tag = "9.9.9";
  check(is_hotfix(hotfix) && !is_hotfix(upgrade));
  for (int lang: {0, 1, 2}) {
    auto const text = prompt_instruction(hotfix, lang);
    check(!text.contains(current_version()) && !text.contains("r0") && !text.contains("r1"));
    check(!text.contains("新版本") && !text.contains("new version"));
  }
  check(prompt_instruction(hotfix, 0).contains("hotfix"));
  check(prompt_instruction(hotfix, 1).contains("热补丁"));
  check(prompt_instruction(hotfix, 2).contains("ホットフィックス"));
  check(prompt_instruction(upgrade, 0) == std::format("dnc v{} → v9.9.9", current_version()));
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
  check(apply_choice(options, "0.4.0", {Choice::later, false}, save) && saves == 2);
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
  auto       parsed  = parse({.json = body, .endpoint = source});
  auto const address = parse({.json = body, .endpoint = "relative/manifest.json"});
  check(!address && address.error() == UpdateError::invalid_url);
  auto const invalid = parse({.json = R"({"version":"-1.0.0"})", .endpoint = source});
  check(!invalid && invalid.error() == UpdateError::invalid_version);
  auto const broken = parse({.json = "{", .endpoint = source});
  check(!broken && broken.error() == UpdateError::invalid_manifest);
  auto const invalid_key = probe(source, "bad");
  check(!invalid_key && invalid_key.error() == UpdateError::invalid_key);
  std::stop_source stopped;
  stopped.request_stop();
  auto const cancelled = probe(source, key, stopped.get_token());
  check(!cancelled && cancelled.error() == UpdateError::cancelled);
  check(
    parsed && parsed->has_target() && parsed->notes[1] == "新版本" && parsed->config.url == base + "/ok/dnc_config.exe"
  );
  check(!parsed->has_archiver());
  check(!parse({.json = R"({"archiver_url":"dnc_archiver.exe",)" + body.substr(1), .endpoint = source}));
  auto manual = parse(
    {.json     = R"({"version":"0.2.0","archive":"dnc_v0.2.0.zip","platforms":["windows"],"notes_zh":"新版本"})",
     .endpoint = source}
  );
  check(manual && !manual->has_target() && manual->tag == "0.2.0" && manual->notes[1] == "新版本");
  auto extra = parse({.json = "{\"unknown\":0," + body.substr(1), .endpoint = source});
  check(extra && extra->has_target() && extra->tag == parsed->tag);
  for (auto bad:
       {body + "x",
        body + std::string(65536, ' '),
        body.substr(1),
        std::string("{}"),
        "{\"version\":\"1.0.0\"," + body.substr(1),
        std::string(R"({"version":"0.2.0","dnc_file":"dnc.exe"})"),
        std::string(R"({"version":"0.2.0","bad":invalid})")})
    check(!parse({.json = bad, .endpoint = source}));
  for (auto path: {"../file.exe", "https://elsewhere.invalid/dnc.exe", "/absolute", "a\\\\b"}) {
    auto copy = body;
    copy.replace(body.find("dnc.exe"), 7, path);
    check(!parse({.json = copy, .endpoint = source}));
  }
  auto race = [&](bool reverse) {
    auto       slow     = endpoint("slow");
    auto       fast     = endpoint("fast");
    auto       start    = chrono::steady_clock::now();
    auto const priority = GetThreadPriority(GetCurrentThread());
    auto       winner   = probe(reverse ? fast + ";" + slow : slow + ";" + fast, key);
    auto       elapsed  = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now() - start);
    std::print("fast source {:d}: {:d} ms\n", reverse ? 1 : 2, static_cast<long long>(elapsed.count()));
    check(GetThreadPriority(GetCurrentThread()) == priority);
    check(winner && winner->game.url == base + "/fast/dnc.exe" && elapsed.count() < 800);
    return std::move(*winner);
  };
  auto release = race(false);
  race(true);
  // Prime each ordering, then compare identical idle / eight races / idle intervals.
  // Repeated curl cancellation must release both easy and multi handles.
  auto const sample = [&] {
    for (int n{}; n < 8; ++n) race(n % 2 != 0);
    std::this_thread::sleep_for(chrono::milliseconds{250});
    return resources();
  };
  std::this_thread::sleep_for(chrono::milliseconds{250});
  auto const before = sample();
  auto const after  = sample();
  std::print(
    "warm handles {:d} -> {:d} threads {:d} -> {:d}\n", before.handles, after.handles, before.threads, after.threads
  );
  check(after.handles <= before.handles + 2 && after.threads <= before.threads + 1);
  check(probe(endpoint("bad") + ";" + source, key).has_value());
  auto const rejected = probe(endpoint("bad") + ";" + endpoint("missing"), key);
  check(!rejected && rejected.error() == UpdateError::signature);
  auto const missing = probe(endpoint("missing") + ";" + endpoint("none"), key);
  check(!missing && missing.error() == UpdateError::transport);
  std::println("loopback: failed, delayed and invalid-signature sources handled");

  Path root = Path("game"), stage = "stage";
  check(fs::create_directory(stage));
  for (bool primary: {false, true})
    for (bool secondary: {false, true}) {
      auto result = probe(endpoint(primary ? "ok" : "missing") + ";" + endpoint(secondary ? "alternate" : "none"), key);
      check(static_cast<bool>(result) == (primary || secondary));
      if (!result) continue;
      if (!primary || !secondary) check(result->game.url == base + (primary ? "/ok/dnc.exe" : "/alternate/dnc.exe"));
      auto folder = stage / std::format("{}-{}", primary, secondary);
      check(fs::create_directory(folder));
      Progress progress{};
      check(download(folder, *result, progress));
      check(read(folder / "dnc.exe") == "new game" && read(folder / "dnc_config.exe") == "new config");
    }
  auto game = root / "dnc.exe", config = root / "dnc_config.exe";
  auto original = read(game);
  check(!original.empty() && !repair(root, release) && !fs::exists(config));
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
    if (test->tag == "0.5.0")
      cancel = std::jthread([&] {
        std::this_thread::sleep_for(chrono::milliseconds(150));
        progress.cancel.request_stop();
      });
    check(!download(stage, *test, progress));
    check(read(game) == original && read(config) == "old config");
    fs::remove(stage / "dnc.exe");
    fs::remove(stage / "dnc_config.exe");
  }
  auto interrupted = probe(endpoint("disconnect") + ";" + endpoint("mirror"), key);
  check(interrupted && interrupted->game.url == base + "/disconnect/dnc.exe");
  Progress retry;
  check(
    download(stage, *interrupted, retry) && retry.bytes.load() == interrupted->game.size + interrupted->config.size
  );
  std::println("loopback: interrupted downloads of both assets recovered on mirror");
  check(read(stage / "dnc.exe") == "new game" && read(stage / "dnc_config.exe") == "new config");
  fs::remove(stage / "dnc.exe");
  fs::remove(stage / "dnc_config.exe");
  auto receive = [&] {
    Progress progress;
    check(download(stage, release, progress));
    check(progress.bytes.load() == release.game.size + release.config.size);
  };
  receive();

  struct RestartTest {
    engine::platform::SingleInstance lock{};
    std::string                      directory;
    fs::path                         config;
    int                              calls{};
  } state{.directory = root.string(), .config = config};

  check(state.lock.acquire("dnc_update_test", state.directory));
  auto unlock = [&] {
    check(state.lock.locked());
    state.lock.release();
    ++state.calls;
  };
  auto relock = [&] {
    check(read(state.config) == "old config");
    check(state.lock.acquire("dnc_update_test", state.directory));
    ++state.calls;
  };
  RestartHooks const hooks{.before_restart = unlock, .after_restart_failure = relock};
  auto               launch = [&](bool success) {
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
  auto const detached = stage / "detached";
  fs::rename(config, detached);
  cleanup(root);
  check(read(root / "dnc_config.exe.old") == "old config");
  fs::rename(detached, config);
  cleanup(root);
  check(!fs::exists(root / "dnc_config.exe.old"));
  fs::remove(game);
  write(game, "second game");
  receive();
  check(install(root, stage, true, [] { return true; }));
  check(read(root / "dnc v0.3.0.exe") == "second game" && read(root / "dnc_config v0.3.0.exe") == "new config");
  auto const linked{probe(endpoint("linked"), key)};
  check(linked && linked->has_archiver());
  auto const tools{root / "tools"};
  check(fs::create_directory(tools));
  auto const                 fake{tools / "dnc_archive.exe"};
  auto const                 renamed{tools / "renamed.EXE"};
  auto const                 other{tools / "archiver.exe"};
  auto const                 original_tool{read("fixture.exe")};
  // A renamed legacy installation has version resources but no dedicated RCDATA marker.
  auto                       old{original_tool};
  constexpr std::string_view marker{"DNC_ARCHIVER_BAN_43_32532_v1"};
  check(old.contains(marker));
  for (auto at{old.find(marker)}; at != old.npos; at = old.find(marker, at + marker.size())) old[at] = '_';
  auto const receive_tools{[&](bool expected) {
    auto const folder{tools / "staging"};
    check(fs::create_directory(folder));
    Progress transfer;
    check(download(folder, *linked, transfer));
    check(fs::exists(folder / "dnc_archiver.exe") == expected);
    check(transfer.bytes.load() == linked->game.size + linked->config.size + (expected ? linked->archiver.size : 0));
    return folder;
  }};
  auto const install_tools{[&](bool expected, bool keep, bool success) {
    auto const folder{receive_tools(expected)};
    check(install(tools, folder, keep, [&] {
      if (expected) check(read(renamed) == original_tool);
      return success;
    }) == success);
    check(fs::remove(folder));
    cleanup(tools);
  }};
  install_tools(false, false, true);
  write(fake, "third-party");
  install_tools(false, false, true);
  check(read(fake) == "third-party" && !find_installed_archiver(tools));
  write(renamed, old);
  write(other, old);
  check(!find_installed_archiver(tools));
  install_tools(false, false, true);
  check(read(renamed) == old && read(other) == old && fs::remove(other));
  check(find_installed_archiver(tools) == renamed);
  install_tools(true, false, false);
  check(read(renamed) == old && read(fake) == "third-party");
  install_tools(true, true, true);
  check(read(tools / "renamed v0.3.0.exe") == old && find_installed_archiver(tools) == renamed);
  install_tools(true, false, true);
  check(!fs::exists(tools / "renamed.EXE.old") && read(fake) == "third-party");

  // Verify revision parsing and GitHub-style signed-ZIP EOCD comment + DEFLATE extraction.

  for (auto const json:
       {R"({"version":"1.2.3","version":"1.2.3"})",
        R"({"version":"1.2.3","x\/y":0,"x/y":1})",
        R"({"version":"1.2.3","revision":1000000000})",
        R"({"version":"1.2.3","field":[1,]})",
        R"({"version":"1.2.3","notes_en":"\u0041"})",
        R"({"version":"1.2.3","archive_file":"../bad.zip"})"})
    check(!parse({.json = json, .endpoint = source}));
  auto const escaped =
    parse({.json = R"({"version":"1.2.3","notes_en":"a\nb","ext":{"name":"\u0041"}})", .endpoint = source});
  check(escaped && escaped->notes[0] == "a\nb");
  auto const rev_manifest = parse({
    .json     = R"({"version":"0.2.0","revision":2,"archive_file":"dnc.zip","notes_zh":"热修"})",
    .endpoint = endpoint("ok"),
  });
  check(rev_manifest && rev_manifest->revision == 2 && rev_manifest->archive_url == base + "/ok/dnc.zip");
  check(!parse({.json = R"({"version":"0.2.0","revision":01})", .endpoint = endpoint("ok")}));
  auto const gh_endpoint = base + "/BAN-43-32532/danmakufu-nc/releases/latest";
  auto const gh_release  = probe(gh_endpoint, key);
  check(gh_release && gh_release->tag == "0.4.0" && gh_release->revision == 2 && !gh_release->archive_url.empty());
  auto const gh_stage = root / "gh-stage";
  check(fs::create_directory(gh_stage));
  Progress gh_progress{};
  check(download(gh_stage, *gh_release, gh_progress));
  check(read(gh_stage / "dnc.exe") == "new game" && read(gh_stage / "dnc_config.exe") == "new config");
  check(!fs::exists(gh_stage / "dnc_update.zip"));
  auto const gh_tampered = probe(base + "/bad-gh/releases/latest", key);
  check(!gh_tampered && gh_tampered.error() == UpdateError::signature);
  auto const store_release = probe(base + "/store-gh/releases/latest", key);
  check(store_release && store_release->tag == "0.4.0");
  auto const store_stage = root / "store-stage";
  check(fs::create_directory(store_stage));
  Progress store_progress{};
  check(download(store_stage, *store_release, store_progress));
  check(read(store_stage / "dnc.exe") == "new game" && read(store_stage / "dnc_config.exe") == "new config");
  auto const bad_sha_zip = root / "bad-sha.zip";
  write(bad_sha_zip, read("bad-sha.zip"));
  auto const bad_sha_stage = root / "bad-sha-stage";
  check(fs::create_directory(bad_sha_stage));
  check(!extract_archive(bad_sha_zip, bad_sha_stage, *gh_release, false));
  check(fs::is_empty(bad_sha_stage));
  auto bad_second          = *gh_release;
  bad_second.config.sha256 = std::string(64, '0');
  check(!extract_archive("good.zip", bad_sha_stage, bad_second, false));
  check(fs::is_empty(bad_sha_stage));
  check(!probe(endpoint("oversize"), key));
  std::println("loopback: revision parsing, GitHub HEAD/Range signed-ZIP comment, DEFLATE/STORE extraction passed");
  std::println("loopback: strict sizes, hash, cancellation, exact repair, rollback, running image, backups passed");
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
  std::println("TaskDialog: three languages, checkboxes, and manual-download dialog passed");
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
  auto id   = PRIMARYLANGID(GetUserDefaultUILanguage());
  check(lang == (id == LANG_CHINESE ? "zh-CN" : id == LANG_JAPANESE ? "ja" : "en"));
  // GDI can cache a deleted font handle. Verify ownership and bounded live GDI resources.
  auto const before = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
  for (unsigned dpi: {96u, 144u, 192u}) {
    std::vector<MessageFont> batch;
    for (unsigned i{}; i < 64; ++i) batch.emplace_back(message_font(dpi + i));
    auto font   = message_font(dpi);
    auto handle = font.get();
    check(handle && GetObjectType(handle) == OBJ_FONT);
    auto owner = std::move(font);
    check(!font && owner.get() == handle);
    owner.reset();
    check(!owner);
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
  auto         start = chrono::steady_clock::time_point{};
  auto         at    = [&](int ms) { return start + chrono::milliseconds{ms}; };
  check(!speed.sample(0, start) && !speed.sample(400, at(400)));
  check(speed.sample(500, at(500)) == 1000.);
  check(speed.sample(1200, at(1200)) == 1000.);
  check(!speed.sample(0, at(1300)) && !speed.sample(10, at(2400)));
  versions();
  network(std::string(arguments[1]), std::string(arguments[2]));
}
