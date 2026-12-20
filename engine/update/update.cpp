module;
#include <cstdlib>
#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>
#include <commctrl.h>
module dnc.engine.update;
import std;
import dnc.engine.unicode;

namespace engine::update {
namespace {
constexpr std::string_view defaults =
    "https://lenen.vip/dnc/manifest.json;"
    "https://github.com/BAN-43-32532/danmakufu-nc/releases/latest/download/manifest.json";
constexpr std::string_view pinned = DNC_UPDATE_PUBLIC_KEY;
constexpr std::size_t max_manifest = 65536;
constexpr std::string_view digits = "0123456789abcdef";
using Digest = std::array<UCHAR, 32>;

struct Hash {
  BCRYPT_HASH_HANDLE handle{};
  Hash() { BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &handle, nullptr, 0, nullptr, 0, 0); }
  ~Hash() { if (handle) BCryptDestroyHash(handle); }
  bool add(std::string_view data) {
    return handle && BCryptHashData(handle, reinterpret_cast<PUCHAR>(const_cast<char*>(data.data())),
                                    static_cast<ULONG>(data.size()), 0) == 0;
  }
  bool finish(Digest& bytes) { return handle && BCryptFinishHash(handle, bytes.data(), 32, 0) == 0; }
};

bool hex64(std::string_view s) { return s.size() == 64 && s.find_first_not_of(digits) == s.npos; }

struct Url {
  std::string_view origin, host, path;
  INTERNET_PORT port{};
  bool secure{};
};
auto url(std::string_view input) -> std::optional<Url> {
  if (input.size() > 2048) return {};
  auto rest = input;
  bool tls = rest.starts_with("https://");
  if (!tls && !rest.starts_with("http://127.0.0.1:")) return {};
  rest.remove_prefix(tls ? 8 : 7);
  auto slash = rest.find('/');
  if (slash == rest.npos || !slash) return {};
  auto authority = rest.substr(0, slash);
  auto colon = authority.find(':');
  auto host = authority.substr(0, colon);
  if (host.empty() || host.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-") != host.npos) return {};
  unsigned port = tls ? 443u : 80u;
  if (colon != authority.npos) {
    auto p = authority.substr(colon+1);
    auto [end, ec] = std::from_chars(p.data(), p.data()+p.size(), port);
    if (ec != std::errc{} || end != p.data()+p.size() || !port || port > 65535) return {};
  }
  auto path = rest.substr(slash);
  if (path.contains("..") || path.contains("//") ||
      path.find_first_not_of("/abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-_~") != path.npos) return {};
  return Url{input.substr(0, input.size()-path.size()), host, path, static_cast<INTERNET_PORT>(port), tls};
}

// Flat UTF-8 JSON. Require literal Unicode, no duplicate or unknown members.
struct Reader {
  std::string_view in;
  void space() { while (!in.empty() && std::string_view(" \r\n\t").contains(in.front())) in.remove_prefix(1); }
  bool take(char ch) {
    space();
    if (!in.starts_with(ch)) return false;
    in.remove_prefix(1);
    return true;
  }
  bool string(std::string& out) {
    if (!take('"')) return false;
    while (!in.empty()) {
      char c = in.front();
      in.remove_prefix(1);
      if (c == '"') return true;
      if (static_cast<unsigned char>(c) < 32) return false;
      if (c == '\\') {
        if (in.empty()) return false;
        auto pos = std::string_view("\"\\/nrt").find(in.front());
        if (pos == in.npos) return false;
        c = "\"\\/\n\r\t"[pos];
        in.remove_prefix(1);
      }
      out.push_back(c);
    }
    return false;
  }
  bool size(std::uint64_t& value) {
    space();
    if (in.empty() || in.front() == '0') return false;
    auto [end, ec] = std::from_chars(in.data(), in.data()+in.size(), value);
    if (ec != std::errc{} || value > 512 * 1024 * 1024) return false;
    in.remove_prefix(static_cast<std::size_t>(end - in.data()));
    return true;
  }
};
} // namespace

auto current_version() noexcept -> std::string_view { return DNC_ENGINE_VERSION; }

bool enabled(std::span<char*> arguments, bool automatic) noexcept {
  if (!automatic) return false;
  if (auto env = std::getenv("DNC_NO_UPDATE"); env && std::string_view(env) == "1") return false;
  for (std::string_view arg : arguments)
    if (arg == "--headless" || arg == "--precompile" || arg == "--warp-render" ||
        arg == "--frame-samples" || arg == "--no-update" || arg == "--profile") return false;
  return true;
}

auto parse(std::string_view json, std::string_view endpoint) -> std::optional<Manifest> {
  auto base = url(endpoint);
  if (!base || !endpoint.ends_with("/manifest.json") || json.size() > max_manifest || !text::from_utf8(json)) return {};
  Reader r{json};
  if (!r.take('{')) return {};
  Manifest m;
  std::set<std::string> keys;
  do {
    std::string k;
    if (!r.string(k) || !keys.insert(k).second || !r.take(':')) return {};
    if (k == "dnc_size" || k == "config_size") {
      if (!r.size(k == "dnc_size" ? m.game.size : m.config.size)) return {};
      continue;
    }
    std::string v;
    if (!r.string(v) || v.size() > 2048) return {};
    if (k == "version") m.tag = v;
    else if (k == "dnc_file") m.game.url = v;
    else if (k == "config_file") m.config.url = v;
    else if (k == "dnc_sha256") m.game.sha256 = v;
    else if (k == "config_sha256") m.config.sha256 = v;
    else if (k == "notes_en") m.notes[0] = v;
    else if (k == "notes_zh") m.notes[1] = v;
    else if (k == "notes_ja") m.notes[2] = v;
    else return {};
  } while (r.take(','));
  if (!r.take('}') || !version(m.tag)) return {};
  r.space();
  if (!r.in.empty()) return {};
  for (auto asset : {&m.game, &m.config}) {
    auto& file = asset->url;
    if (!asset->size || !hex64(asset->sha256) || file.empty() || file.starts_with('/')) return {};
    if (!file.contains(':')) file = std::string(endpoint.substr(0, endpoint.rfind('/')+1)) + file;
    auto target = url(file);
    if (!target || target->origin != base->origin) return {};
  }
  if (m.game.url == m.config.url) return {};
  return m;
}

bool verify(std::string_view bytes, std::string_view signature, std::string_view public_key) {
  if (bytes.size() > max_manifest || signature.size() != 64 || public_key.size() != 128) return false;
  struct Blob { BCRYPT_ECCKEY_BLOB header; UCHAR xy[64]; } blob{{BCRYPT_ECDSA_PUBLIC_P256_MAGIC, 32}, {}};
  for (unsigned i = 0; i < 64; ++i) {
    auto hi = digits.find(public_key[2*i]), lo = digits.find(public_key[2*i+1]);
    if (hi == digits.npos || lo == digits.npos) return false;
    blob.xy[i] = static_cast<UCHAR>(hi * 16 + lo);
  }
  Hash hash;
  Digest digest{};
  if (!hash.add(bytes) || !hash.finish(digest)) return false;
  BCRYPT_KEY_HANDLE key{};
  if (BCryptImportKeyPair(BCRYPT_ECDSA_P256_ALG_HANDLE, nullptr, BCRYPT_ECCPUBLIC_BLOB, &key,
                          reinterpret_cast<PUCHAR>(&blob), sizeof(blob), 0)) return false;
  auto status = BCryptVerifySignature(key, nullptr, digest.data(), 32,
      reinterpret_cast<PUCHAR>(const_cast<char*>(signature.data())), 64, 0);
  BCryptDestroyKey(key);
  return status == 0;
}

namespace {
struct Http {
  HMODULE dll = LoadLibraryExW(L"winhttp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  template<class T> T function(std::string_view name) const {
    return dll ? std::bit_cast<T>(GetProcAddress(dll, name.data())) : nullptr;
  }
#define DNC_HTTP(name) decltype(&WinHttp##name) name = function<decltype(&WinHttp##name)>("WinHttp" #name)
  DNC_HTTP(Open);
  DNC_HTTP(Connect);
  DNC_HTTP(OpenRequest);
  DNC_HTTP(SetTimeouts);
  DNC_HTTP(SetOption);
  DNC_HTTP(SetStatusCallback);
  DNC_HTTP(SendRequest);
  DNC_HTTP(ReceiveResponse);
  DNC_HTTP(QueryHeaders);
  DNC_HTTP(ReadData);
  DNC_HTTP(CloseHandle);
#undef DNC_HTTP
  bool ready() const {
    return Open && Connect && OpenRequest && SetTimeouts && SetOption && SetStatusCallback &&
           SendRequest && ReceiveResponse && QueryHeaders && ReadData && CloseHandle;
  }
};

struct Connection {
  Http const& api;
  HINTERNET handle;
  ~Connection() { if (handle) api.CloseHandle(handle); }
};

struct Completion {
  std::mutex mutex;
  std::condition_variable changed;
  DWORD event{}, length{};
  bool closed{};

  static void CALLBACK notify(HINTERNET, DWORD_PTR opaque, DWORD status, void*, DWORD size) noexcept {
    if (!opaque) return;
    auto& self = *reinterpret_cast<Completion*>(opaque);
    std::lock_guard guard(self.mutex);
    if (status == WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING) self.closed = true;
    else {
      self.event = status;
      self.length = size;
    }
    self.changed.notify_one();
  }
  bool wait(DWORD expected, std::stop_token stop, int ms) {
    std::stop_callback interrupt(stop, [&] {
      std::lock_guard guard(mutex);
      changed.notify_one();
    });
    std::unique_lock guard(mutex);
    return changed.wait_for(guard, std::chrono::milliseconds(ms), [&]{ return event != 0 || stop.stop_requested(); })
        && std::exchange(event, 0) == expected && !stop.stop_requested();
  }
};

Http const& winhttp() {
  static Http const api;
  return api;
}

// WinHTTP retains per-session resources. Share a session within each proxy policy,
// but keep timeouts, callbacks, cancellation and file buffers local to each request.
HINTERNET session(bool secure) {
  auto open = [](DWORD policy) {
    return winhttp().Open(L"Danmakufu-NC/" DNC_ENGINE_VERSION, policy, nullptr, nullptr, WINHTTP_FLAG_ASYNC);
  };
  if (secure) {
    static Connection online{winhttp(), open(WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY)};
    return online.handle;
  }
  static Connection loopback{winhttp(), open(WINHTTP_ACCESS_TYPE_NO_PROXY)};
  return loopback.handle;
}

template<class Consume>
bool request(std::string_view address, std::uint64_t limit, std::stop_token stop, bool binary, Consume consume) {
  auto parsed = url(address);
  if (!parsed || stop.stop_requested()) return false;
  static Http const& api = winhttp();
  if (!api.ready()) return false;
  auto shared = session(parsed->secure);
  if (!shared) return false;
  int timeout = binary ? 15000 : 3000;
  auto host = text::from_utf8(parsed->host), path = text::from_utf8(parsed->path);
  if (!host || !path) return false;
  Connection connection{api, api.Connect(shared, host->c_str(), parsed->port, 0)};
  if (!connection.handle) return false;
  std::array<char, 32768> buffer;
  Completion state;
  auto const req = api.OpenRequest(connection.handle, L"GET", path->c_str(), nullptr, nullptr, nullptr,
                                   parsed->secure ? WINHTTP_FLAG_SECURE : 0);
  if (!req) return false;
  struct Pending {
    HINTERNET handle;
    Completion& state;
    bool registered{};
    ~Pending() {
      api.CloseHandle(handle);
      // Async callbacks can outlive CloseHandle. Keep the buffer and context alive
      // through the final HANDLE_CLOSING notification, including on cancellation.
      if (registered) {
        std::unique_lock guard(state.mutex);
        state.changed.wait(guard, [&]{ return state.closed; });
      }
    }
  } pending{req, state};
  DWORD redirect = parsed->secure ? WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP : WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
  DWORD_PTR ctx = reinterpret_cast<DWORD_PTR>(&state);
  DWORD disable = WINHTTP_DISABLE_COOKIES;
  if (!api.SetTimeouts(req, 2000, 2000, 3000, timeout) ||
      !api.SetOption(req, WINHTTP_OPTION_DISABLE_FEATURE, &disable, sizeof(disable)) ||
      !api.SetOption(req, WINHTTP_OPTION_REDIRECT_POLICY, &redirect, sizeof(redirect)) ||
      !api.SetOption(req, WINHTTP_OPTION_CONTEXT_VALUE, &ctx, sizeof(ctx))) return false;
  if (api.SetStatusCallback(req, Completion::notify, WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS |
      WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING, 0) == WINHTTP_INVALID_STATUS_CALLBACK) return false;
  pending.registered = true;
  if (stop.stop_requested() || !api.SendRequest(req, nullptr, 0, nullptr, 0, 0, ctx) ||
      !state.wait(WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE, stop, 5000) ||
      !api.ReceiveResponse(req, nullptr) || !state.wait(WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE, stop, timeout)) return false;
  DWORD code{}, size = sizeof(code);
  if (!api.QueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &size, nullptr)
      || code != 200) return false;
  auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(binary ? 900 : 4);
  while (!stop.stop_requested() && std::chrono::steady_clock::now() < deadline) {
    if (!api.ReadData(req, buffer.data(), static_cast<DWORD>(buffer.size()), nullptr)
        || !state.wait(WINHTTP_CALLBACK_STATUS_READ_COMPLETE, stop, timeout)) return false;
    auto n = state.length;
    if (!n) return !binary || !limit;
    if (n > limit || !consume(std::string_view(buffer.data(), n))) return false;
    limit -= n;
  }
  return false;
}

auto fetch_manifest(std::string_view endpoint, std::string_view key, std::stop_token stop) -> std::optional<Manifest> {
  if (!endpoint.ends_with("/manifest.json")) return {};
  auto signature_url = std::string(endpoint.substr(0, endpoint.size()-4)) + "sig";
  std::string body, signature;
  if (!request(endpoint, max_manifest, stop, false, [&](auto data){ body.append(data); return true; }) ||
      !request(signature_url, 64, stop, false, [&](auto data){ signature.append(data); return true; }) ||
      !verify(body, signature, key)) return {};
  return parse(body, endpoint);
}
} // namespace

auto probe(std::string_view endpoints, std::string_view key, std::stop_token stop) -> std::optional<Manifest> {
  if (key.size() != 128 || key.find_first_not_of(digits) != key.npos || stop.stop_requested()) return {};
  std::optional<Manifest> result;
  std::mutex lock;
  std::stop_source cancel;
  std::stop_callback on_stop(stop, [&]{ cancel.request_stop(); });
  auto race = [&](std::string_view endpoint, std::string_view alternate) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
    auto candidate = fetch_manifest(endpoint, key, cancel.get_token());
    if (!candidate) return;
    std::lock_guard guard(lock);
    if (result || stop.stop_requested()) return;
    cancel.request_stop();
    // The alternate supplies bytes only. Never change the approved version, size or digest.
    if (alternate.ends_with("/manifest.json") && url(alternate) && alternate != endpoint) {
      auto base = endpoint.substr(0, endpoint.rfind('/')+1);
      auto mirror = alternate.substr(0, alternate.rfind('/')+1);
      for (auto asset : {&candidate->game, &candidate->config}) {
        auto path = std::string_view(asset->url);
        path.remove_prefix(path.starts_with(base) ? base.size() : path.rfind('/')+1);
        asset->mirror = std::string(mirror) + std::string(path);
      }
    }
    result = std::move(candidate);
  };
  auto split = endpoints.find(';');
  std::jthread other;
  auto first = endpoints.substr(0,split);
  auto second = split == endpoints.npos ? std::string_view{} : endpoints.substr(split+1);
  if (!second.empty()) other = std::jthread(race, second, first);
  race(first, second);
  if (other.joinable()) other.join();
  return result;
}

namespace {
struct File {
  HANDLE handle;
  ~File() { if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle); }
};

bool transfer(Path const& dest, Asset const& asset, std::stop_token stop, Progress* progress) {
  if (stop.stop_requested()) return false;
  File file{CreateFileW(dest.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr)};
  if (file.handle == INVALID_HANDLE_VALUE) return false;
  auto start = progress ? progress->bytes.load() : 0;
  auto attempt = [&](std::string_view address) {
    Hash hash;
    Digest digest{};
    auto write = [&](std::string_view data) {
      DWORD n{};
      if (!hash.add(data) || !WriteFile(file.handle, data.data(), static_cast<DWORD>(data.size()), &n, nullptr)
          || n != data.size()) return false;
      if (progress) progress->bytes.fetch_add(n, std::memory_order_relaxed);
      return true;
    };
    if (!request(address, asset.size, stop, true, write) || !hash.finish(digest)) return false;
    std::string hex;
    for (auto byte : digest) {
      hex += digits[byte >> 4];
      hex += digits[byte & 15];
    }
    return !stop.stop_requested() && hex == asset.sha256 && FlushFileBuffers(file.handle);
  };
  if (attempt(asset.url)) return true;
  if (stop.stop_requested() || asset.mirror.empty()) return false;
  if (!SetFilePointerEx(file.handle, {}, nullptr, FILE_BEGIN) || !SetEndOfFile(file.handle)) return false;
  if (progress) progress->bytes.store(start);
  return attempt(asset.mirror);
}

bool absent(Path const& file) {
  return GetFileAttributesW(file.c_str()) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND;
}
constexpr auto game_name = L"dnc.exe";
constexpr auto config_name = L"dnc_config.exe";

struct Stage {
  Path folder;
  explicit Stage(Path const& root) {
    std::uint64_t nonce{};
    if (BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(&nonce), sizeof(nonce), BCRYPT_USE_SYSTEM_PREFERRED_RNG)) return;
    auto candidate = root / std::format(L"dnc_update_{:016x}", nonce);
    if (CreateDirectoryW(candidate.c_str(), nullptr)) folder = std::move(candidate);
  }
  ~Stage() {
    if (folder.empty()) return;
    DeleteFileW((folder / game_name).c_str());
    DeleteFileW((folder / config_name).c_str());
    RemoveDirectoryW(folder.c_str());
  }
};
} // namespace

void cleanup(Path const& root) {
  for (auto name : {L"dnc.exe.old", L"dnc_config.exe.old"}) DeleteFileW((root / name).c_str());
}

bool repair(Path const& root, Manifest const& release, std::stop_token stop) {
  auto target = root / config_name;
  if (release.tag != current_version() || !absent(target)) return false;
  Stage stage(root);
  auto file = stage.folder / config_name;
  return !stage.folder.empty() && transfer(file, release.config, stop, nullptr) && !stop.stop_requested()
      && MoveFileExW(file.c_str(), target.c_str(), MOVEFILE_WRITE_THROUGH);
}

bool download(Path const& folder, Manifest const& release, Progress& progress) {
  auto token = progress.cancel.get_token();
  return transfer(folder / game_name, release.game, token, &progress) &&
         transfer(folder / config_name, release.config, token, &progress);
}

namespace {
struct Replacement {
  Path live, saved, incoming;
  bool existed{};

  Replacement(Path const& root, Path const& stage, std::wstring_view name, bool keep)
      : live(root / name), saved(live), incoming(stage / name) {
    if (!keep) saved += L".old";
    else {
      auto base = live.stem().native() + L" v" + text::from_utf8(current_version()).value_or(L"");
      saved = root / (base + L".exe");
      for (int i = 2; i <= 100 && !absent(saved); ++i)
        saved = root / (base + std::format(L" ({}).exe", i));
    }
  }

  bool apply() {
    existed = !absent(live);
    if (existed) {
      auto attrs = GetFileAttributesW(live.c_str());
      if ((attrs & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) || !absent(saved)) return false;
      // ReplaceFile exchanges a file and creates its backup in one operation.
      if (ReplaceFileW(live.c_str(), incoming.c_str(), saved.c_str(), 0, nullptr, nullptr)) return true;
      if (!absent(saved)) {
        if (absent(live)) MoveFileW(saved.c_str(), live.c_str());
        return false;
      }
      // Windows may allow a running image to be renamed but not overwritten.
      if (!MoveFileExW(live.c_str(), saved.c_str(), MOVEFILE_WRITE_THROUGH)) return false;
    }
    if (MoveFileExW(incoming.c_str(), live.c_str(), MOVEFILE_WRITE_THROUGH)) return true;
    if (existed) MoveFileW(saved.c_str(), live.c_str());
    return false;
  }

  void rollback() const {
    if (!existed) DeleteFileW(live.c_str());
    else if (!MoveFileExW(saved.c_str(), live.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
      OutputDebugStringW(L"DNC: rollback failed, retain the backup.\n");
  }
};
} // namespace

bool install(Path const& root, Path const& folder, bool keep, std::function<bool()> const& launch) {
  Replacement game(root, folder, game_name, keep), config(root, folder, config_name, keep);
  if (!config.apply()) return false;
  if (game.apply()) {
    if (launch()) return true;
    game.rollback();
  }
  config.rollback();
  return false;
}

namespace {
using Label = std::array<LPCWSTR, 3>;
constexpr Label titles{L"Danmakufu: New Classic Update", L"弹幕风：新典 更新", L"Danmakufu: New Classic 更新"};
constexpr Label accept{L"Download && Update", L"下载并更新", L"ダウンロードして更新"};
constexpr Label ignore{L"Skip This Version", L"忽略此版本", L"このバージョンをスキップ"};
constexpr Label later{L"Later", L"稍后", L"後で"};
constexpr Label automatic{L"Check for updates on startup", L"启动时检查更新", L"起動時に更新を確認"};
constexpr Label preserve{L"Keep previous version", L"保留旧版", L"旧バージョンを残す"};
constexpr Label downloading{L"Downloading update", L"正在下载更新", L"更新をダウンロード中"};
constexpr Label cancel_label{L"Cancel", L"取消", L"キャンセル"};
constexpr Label failed{L"Update failed. Please retry later.", L"更新失败，请稍后重试。", L"更新に失敗しました。後でもう一度お試しください。"};
constexpr Label save_error{L"Could not save update preferences.", L"无法保存更新设置。", L"更新設定を保存できません。"};
constexpr int fetch_id = 101, skip_id = 102, later_id = 103, keep_id = 104;

auto task_dialog() {
  static auto library = LoadLibraryExW(L"comctl32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  static auto show = library ? std::bit_cast<decltype(&TaskDialogIndirect)>(GetProcAddress(library, "TaskDialogIndirect")) : nullptr;
  return show;
}

struct Question {
  int language;
  HWND keep{};
  bool checked{true};
};

HRESULT CALLBACK question_callback(HWND dialog, UINT event, WPARAM, LPARAM, LONG_PTR opaque) {
  auto& question = *reinterpret_cast<Question*>(opaque);
  if (event == TDN_CREATED) {
    // Some ComCtl32 versions draw verification via DirectUI without a child HWND.
    // Use a dedicated footer row so both options stay independently accessible.
    RECT client{};
    GetClientRect(dialog, &client);
    auto const dpi = static_cast<int>(GetDpiForWindow(dialog));
    int const x = MulDiv(14, dpi, 96), h = MulDiv(22, dpi, 96);
    question.keep = CreateWindowExW(0, L"Button", preserve[question.language],
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, x, client.bottom-h-MulDiv(7,dpi,96),
        client.right-2*x, h, dialog, reinterpret_cast<HMENU>(INT_PTR(keep_id)), GetModuleHandleW(nullptr), nullptr);
    auto font = SendMessageW(dialog, WM_GETFONT, 0, 0);
    SendMessageW(question.keep, WM_SETFONT, font ? font : reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
    SetWindowPos(question.keep, HWND_TOP, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE);
    SendMessageW(question.keep, BM_SETCHECK, BST_CHECKED, 0);
  } else if (event == TDN_BUTTON_CLICKED && question.keep) {
    question.checked = SendMessageW(question.keep, BM_GETCHECK, 0, 0) == BST_CHECKED;
  }
  return S_OK;
}
} // namespace

auto prompt(void* owner, Manifest const& release, int language) -> Choice {
  auto show = task_dialog();
  if (!show) return {};
  auto versions = text::from_utf8(std::format("Danmakufu: New Classic  {} → {}", current_version(), release.tag));
  auto notes = text::from_utf8(release.notes[language].empty() ? release.notes[0] : release.notes[language]);
  if (!versions || !notes) return {};
  TASKDIALOG_BUTTON buttons[]{{fetch_id, accept[language]}, {skip_id, ignore[language]}, {later_id, later[language]}};
  Question question{language};
  TASKDIALOGCONFIG dialog{};
  dialog.cbSize = sizeof(dialog);
  dialog.hwndParent = static_cast<HWND>(owner);
  dialog.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_VERIFICATION_FLAG_CHECKED;
  dialog.cxWidth = 330;
  dialog.pszWindowTitle = titles[language];
  dialog.pszMainInstruction = versions->c_str();
  dialog.pszContent = notes->c_str();
  dialog.pszVerificationText = automatic[language];
  dialog.pszFooter = L"\u00a0\n\u00a0";
  dialog.cButtons = 3;
  dialog.pButtons = buttons;
  dialog.nDefaultButton = later_id;
  dialog.pfCallback = question_callback;
  dialog.lpCallbackData = reinterpret_cast<LONG_PTR>(&question);
  int selected{};
  BOOL check = TRUE;
  if (FAILED(show(&dialog, &selected, nullptr, &check))) return {};
  return {selected == fetch_id ? Choice::fetch : selected == skip_id ? Choice::skip : Choice::later,
          check != FALSE, question.checked};
}

bool apply_choice(Options& options, std::string_view remote, Choice choice, Save const& save) {
  if (choice.automatic && choice.action != Choice::skip) return true;
  if (!choice.automatic) options["auto_update"] = "0";
  if (choice.action == Choice::skip) options["ignored_update_version"] = remote;
  return save();
}

namespace {
struct Transfer {
  Path const& folder;
  Manifest const& release;
  Progress progress{};
  std::atomic<bool> done{};
  bool verified{}, cancelled{}, finishing{};
  std::jthread worker{};
};

HRESULT CALLBACK progress_callback(HWND window, UINT event, WPARAM button, LPARAM, LONG_PTR opaque) {
  auto& t = *reinterpret_cast<Transfer*>(opaque);
  if (event == TDN_CREATED) {
    t.worker = std::jthread([&t] {
      t.verified = download(t.folder, t.release, t.progress);
      t.done.store(true);
    });
  } else if (event == TDN_TIMER) {
    auto total = t.release.game.size + t.release.config.size;
    auto bytes = t.progress.bytes.load();
    auto percent = bytes * 100 / total;
    auto line = std::format(L"{} / {} B   ({}%)", bytes, total, percent);
    SendMessageW(window, TDM_SET_ELEMENT_TEXT, TDE_CONTENT, reinterpret_cast<LPARAM>(line.c_str()));
    SendMessageW(window, TDM_SET_PROGRESS_BAR_POS, percent, 0);
    if (t.done.load()) {
      t.finishing = true;
      SendMessageW(window, TDM_CLICK_BUTTON, IDCANCEL, 0);
    }
  } else if (event == TDN_BUTTON_CLICKED && button == IDCANCEL && !t.finishing) {
    t.cancelled = true;
    t.progress.cancel.request_stop();
  }
  return S_OK;
}

bool restart(Path const& root) {
  STARTUPINFOW start{};
  start.cb = sizeof(start);
  PROCESS_INFORMATION process{};
  std::wstring command = GetCommandLineW();
  if (!CreateProcessW((root / game_name).c_str(), command.data(), nullptr, nullptr, FALSE, 0,
                      nullptr, nullptr, &start, &process)) return false;
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  return true;
}

bool run_update(HWND owner, Path const& root, Manifest const& release, int language, bool keep) {
  Stage stage(root);
  if (stage.folder.empty()) {
    MessageBoxW(owner, failed[language], titles[language], MB_OK | MB_ICONERROR);
    return false;
  }
  Transfer t{stage.folder, release};
  TASKDIALOG_BUTTON button{IDCANCEL, cancel_label[language]};
  TASKDIALOGCONFIG d{};
  d.cbSize = sizeof(d);
  d.hwndParent = owner;
  d.pszWindowTitle = titles[language];
  d.pszMainInstruction = downloading[language];
  d.pszContent = L"0%";
  d.dwFlags = TDF_SHOW_PROGRESS_BAR | TDF_CALLBACK_TIMER | TDF_ALLOW_DIALOG_CANCELLATION;
  d.cButtons = 1;
  d.pButtons = &button;
  d.pfCallback = progress_callback;
  d.lpCallbackData = reinterpret_cast<LONG_PTR>(&t);
  auto show = task_dialog();
  if (!show || FAILED(show(&d, nullptr, nullptr, nullptr))) t.cancelled = true;
  t.progress.cancel.request_stop();
  if (t.worker.joinable()) t.worker.join();
  if (t.cancelled) return false;
  if (t.verified && install(root, stage.folder, keep, [&]{ return restart(root); })) return true;
  MessageBoxW(owner, failed[language], titles[language], MB_OK | MB_ICONERROR);
  return false;
}
} // namespace

struct Check::State {
  Path root;
  Options& options;
  Save save;
  std::optional<Manifest> found;
  std::atomic<bool> ready{};
  std::jthread worker;

  State(Path directory, Options& settings, Save persist)
    : root(std::move(directory)), options(settings), save(std::move(persist)) {}

  void run(std::stop_token stop) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
    cleanup(root);
    if (pinned.empty()) { ready.store(true); return; }
    auto override_url = std::getenv("DNC_UPDATE_ENDPOINTS");
    auto release = probe(override_url ? std::string_view(override_url) : defaults, pinned, stop);
    if (stop.stop_requested()) return;
    if (!release) OutputDebugStringW(L"DNC: no verified update manifest available.\n");
    else if (release->tag == current_version()) repair(root, *release, stop);
    else if (newer(release->tag, current_version())) found = std::move(release);
    ready.store(true);
  }
};

Check::Check() = default;
Check::~Check() = default;

void Check::begin(std::span<char*> arguments, Options& options, Save save) {
  if (!enabled(arguments, options.at("auto_update") == "1")) return;
  std::wstring path(32768, L'\0');
  auto length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
  if (!length || length >= path.size()) return;
  path.resize(length);
  auto exe = Path(path);
  if (exe.filename() != game_name) return;
  state_ = std::make_unique<State>(exe.parent_path(), options, std::move(save));
  state_->worker = std::jthread([state = state_.get()](std::stop_token stop){ state->run(stop); });
}

bool Check::poll(void* parent, bool initial) {
  if (!state_ || !state_->ready.load()) return false;
  state_->ready.store(false);
  auto& s = *state_;
  if (!initial || !s.found || s.options.at("ignored_update_version") == s.found->tag) return false;
  auto& lang = s.options.at("ui_language");
  int language = lang == "zh-CN" ? 1 : lang == "ja" ? 2 : 0;
  auto owner = static_cast<HWND>(parent);
  auto choice = prompt(parent, *s.found, language);
  if (!apply_choice(s.options, s.found->tag, choice, s.save))
    MessageBoxW(owner, save_error[language], titles[language], MB_OK | MB_ICONWARNING);
  return choice.action == Choice::fetch && run_update(owner, s.root, *s.found, language, choice.keep);
}
} // namespace engine::update
