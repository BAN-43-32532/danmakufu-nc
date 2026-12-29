module;
// clang-format off
#include <version>
#include <windows.h>
#include <bcrypt.h>
#include <commctrl.h>
#include <shellapi.h>
#include <winhttp.h>
#include <winver.h>
// clang-format on
module dnc.engine.platform.update;
import std;
import dnc.vendor.sdl;
import dnc.engine.platform;
import dnc.engine.core.type;
import dnc.engine.core.directory;
import dnc.engine.asset.unicode;

namespace engine::update {
namespace {
constexpr std::string_view defaults =
  "https://lenen.vip/dnc/manifest.json;"
  "https://github.com/BAN-43-32532/danmakufu-nc/releases/latest/download/manifest.json";
constexpr std::wstring_view download_site_lenen  = L"https://lenen.vip/dnc";
constexpr std::wstring_view download_site_github = L"https://github.com/BAN-43-32532/danmakufu-nc/releases/latest";
constexpr std::string_view  pinned               = DNC_UPDATE_PUBLIC_KEY;
constexpr std::string_view  digits               = "0123456789abcdef";
using Digest                                     = std::array<UCHAR, 32>;

auto environment(char const* name) -> std::string {
  auto size = GetEnvironmentVariableA(name, nullptr, 0);
  if (!size) return {};
  std::string value(size, '\0');
  auto        n = GetEnvironmentVariableA(name, value.data(), size);
  if (!n || n >= size) return {};
  value.resize(n);
  return value;
}

struct Hash {
  BCRYPT_HASH_HANDLE handle{};

  Hash() { BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &handle, nullptr, 0, nullptr, 0, 0); }

  ~Hash() {
    if (handle) BCryptDestroyHash(handle);
  }

  auto add(std::span<char> data) -> bool {
    return handle
        && BCryptHashData(handle, reinterpret_cast<PUCHAR>(data.data()), static_cast<ULONG>(data.size()), 0) == 0;
  }

  auto finish(Digest& bytes) -> bool { return handle && BCryptFinishHash(handle, bytes.data(), 32, 0) == 0; }
};

auto hex64(std::string_view s) -> bool { return s.size() == 64 && s.find_first_not_of(digits) == s.npos; }

struct Url {
  std::string_view origin, host, path;
  INTERNET_PORT    port{};
  bool             secure{};
};

auto url(std::string_view input) -> std::expected<Url, UpdateError> {
  if (input.size() > limit::max_update_field_bytes) return std::unexpected{UpdateError::invalid_url};
  auto rest = input;
  bool tls  = rest.starts_with("https://");
  if (!tls && !rest.starts_with("http://127.0.0.1:")) return std::unexpected{UpdateError::invalid_url};
  rest.remove_prefix(tls ? 8 : 7);
  auto slash = rest.find('/');
  if (slash == rest.npos || !slash) return std::unexpected{UpdateError::invalid_url};
  auto authority = rest.substr(0, slash);
  auto colon     = authority.find(':');
  auto host      = authority.substr(0, colon);
  if (
    host.empty()
    || host.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-") != host.npos
  )
    return std::unexpected{UpdateError::invalid_url};
  unsigned port = tls ? 443u : 80u;
  if (colon != authority.npos) {
    auto p         = authority.substr(colon + 1);
    auto [end, ec] = std::from_chars(p.data(), p.data() + p.size(), port);
    if (ec != std::errc{} || end != p.data() + p.size() || !port || port > std::numeric_limits<INTERNET_PORT>::max())
      return std::unexpected{UpdateError::invalid_url};
  }
  auto path = rest.substr(slash);
  if (
    path.contains("..")
    || path.contains("//")
    || path.find_first_not_of("/abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-_~") != path.npos
  )
    return std::unexpected{UpdateError::invalid_url};
  return Url{input.substr(0, input.size() - path.size()), host, path, static_cast<INTERNET_PORT>(port), tls};
}

// UTF-8 JSON. Require literal Unicode, no duplicate members; unknown future fields are skipped strictly.
struct Reader {
  std::string_view in;

  auto space() -> void {
    while (!in.empty() && std::string_view(" \r\n\t").contains(in.front())) in.remove_prefix(1);
  }

  auto take(char ch) -> bool {
    space();
    if (!in.starts_with(ch)) return false;
    in.remove_prefix(1);
    return true;
  }

  auto string(std::string& out) -> bool {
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

  auto skip_string() -> bool {
    if (!take('"')) return false;
    while (!in.empty()) {
      char c = in.front();
      in.remove_prefix(1);
      if (c == '"') return true;
      if (static_cast<unsigned char>(c) < 32) return false;
      if (c == '\\') {
        if (in.empty()) return false;
        char e = in.front();
        in.remove_prefix(1);
        if (e == 'u') {
          if (in.size() < 4) return false;
          for (unsigned i = 0; i < 4; ++i) {
            char h = in[i];
            if (!((h >= '0' && h <= '9') || (h >= 'a' && h <= 'f') || (h >= 'A' && h <= 'F'))) return false;
          }
          in.remove_prefix(4);
        } else if (!std::string_view("\"\\/bfnrt").contains(e)) return false;
      }
    }
    return false;
  }

  auto skip_number() -> bool {
    space();
    if (in.starts_with('-')) in.remove_prefix(1);
    if (in.empty()) return false;
    if (in.front() == '0') in.remove_prefix(1);
    else if (in.front() >= '1' && in.front() <= '9') {
      while (!in.empty() && in.front() >= '0' && in.front() <= '9') in.remove_prefix(1);
    } else return false;
    if (in.starts_with('.')) {
      in.remove_prefix(1);
      if (in.empty() || in.front() < '0' || in.front() > '9') return false;
      while (!in.empty() && in.front() >= '0' && in.front() <= '9') in.remove_prefix(1);
    }
    if (in.starts_with('e') || in.starts_with('E')) {
      in.remove_prefix(1);
      if (in.starts_with('+') || in.starts_with('-')) in.remove_prefix(1);
      if (in.empty() || in.front() < '0' || in.front() > '9') return false;
      while (!in.empty() && in.front() >= '0' && in.front() <= '9') in.remove_prefix(1);
    }
    return true;
  }

  auto skip_value(unsigned depth = 0) -> bool {
    if (depth > limit::max_update_depth) return false;
    space();
    if (in.empty()) return false;
    switch (in.front()) {
    case '"': return skip_string();
    case '{': {
      in.remove_prefix(1);
      if (take('}')) return true;
      do {
        if (!skip_string() || !take(':') || !skip_value(depth + 1)) return false;
      } while (take(','));
      return take('}');
    }
    case '[': {
      in.remove_prefix(1);
      if (take(']')) return true;
      do {
        if (!skip_value(depth + 1)) return false;
      } while (take(','));
      return take(']');
    }
    case 't':
      if (!in.starts_with("true")) return false;
      in.remove_prefix(4);
      return true;
    case 'f':
      if (!in.starts_with("false")) return false;
      in.remove_prefix(5);
      return true;
    case 'n':
      if (!in.starts_with("null")) return false;
      in.remove_prefix(4);
      return true;
    default: return skip_number();
    }
  }

  auto size(std::uint64_t& value) -> bool {
    space();
    if (in.empty() || in.front() == '0') return false;
    auto [end, ec] = std::from_chars(in.data(), in.data() + in.size(), value);
    if (ec != std::errc{} || value > limit::max_update_asset_bytes) return false;
    in.remove_prefix(static_cast<std::size_t>(end - in.data()));
    return true;
  }
};
}  // namespace

auto current_version() noexcept -> std::string_view { return DNC_ENGINE_VERSION; }

auto enabled(std::span<std::string_view const> arguments, bool automatic) noexcept -> bool {
  if (!automatic) return false;
  if (environment("DNC_NO_UPDATE") == "1") return false;
  for (std::string_view arg: arguments)
    if (
      arg == "--headless"
      || arg == "--precompile"
      || arg == "--warp-render"
      || arg == "--frame-samples"
      || arg == "--no-update"
      || arg == "--profile"
    )
      return false;
  return true;
}

auto parse(ManifestInput input) -> ManifestResult {
  auto const [json, endpoint] = input;
  auto base                   = url(endpoint);
  if (!base || !endpoint.ends_with("/manifest.json")) return std::unexpected{UpdateError::invalid_url};
  if (json.size() > limit::max_update_manifest_bytes || !text::from_utf8(json))
    return std::unexpected{UpdateError::invalid_manifest};
  Reader r{json};
  if (!r.take('{')) return std::unexpected{UpdateError::invalid_manifest};
  Manifest              m;
  std::set<std::string> keys;
  bool                  any_asset_field = false;
  do {
    std::string k;
    if (!r.string(k) || !keys.insert(k).second || !r.take(':')) return std::unexpected{UpdateError::invalid_manifest};
    if (k == "dnc_size" || k == "config_size" || k == "archiver_size") {
      any_asset_field = true;
      if (!r.size(k == "archiver_size" ? m.archiver.size : k == "dnc_size" ? m.game.size : m.config.size))
        return std::unexpected{UpdateError::invalid_asset};
      continue;
    }
    if (
      k == "version"
      || k == "dnc_file"
      || k == "config_file"
      || k == "dnc_sha256"
      || k == "config_sha256"
      || k == "archiver_url"
      || k == "archiver_sha256"
      || k == "notes_en"
      || k == "notes_zh"
      || k == "notes_ja"
    ) {
      std::string v;
      if (!r.string(v) || v.size() > limit::max_update_field_bytes)
        return std::unexpected{UpdateError::invalid_manifest};
      if (k == "version") m.tag = v;
      else if (k == "dnc_file") {
        any_asset_field = true;
        m.game.url      = v;
      } else if (k == "config_file") {
        any_asset_field = true;
        m.config.url    = v;
      } else if (k == "dnc_sha256") {
        any_asset_field = true;
        m.game.sha256   = v;
      } else if (k == "config_sha256") {
        any_asset_field = true;
        m.config.sha256 = v;
      } else if (k == "archiver_url" || k == "archiver_sha256") {
        any_asset_field                                            = true;
        (k == "archiver_url" ? m.archiver.url : m.archiver.sha256) = std::move(v);
      } else if (k == "notes_en") m.notes[0] = v;
      else if (k == "notes_zh") m.notes[1] = v;
      else if (k == "notes_ja") m.notes[2] = v;
      continue;
    }
    if (!r.skip_value()) return std::unexpected{UpdateError::invalid_manifest};
  } while (r.take(','));
  if (!r.take('}')) return std::unexpected{UpdateError::invalid_manifest};
  if (!version(m.tag)) return std::unexpected{UpdateError::invalid_version};
  r.space();
  if (!r.in.empty()) return std::unexpected{UpdateError::invalid_manifest};
  if (any_asset_field) {
    for (auto asset: {&m.game, &m.config, &m.archiver}) {
      if (
        asset == &m.archiver
        && !keys.contains("archiver_url")
        && !keys.contains("archiver_sha256")
        && !keys.contains("archiver_size")
      )
        continue;
      auto& file = asset->url;
      if (!asset->size || !hex64(asset->sha256) || file.empty() || file.starts_with('/'))
        return std::unexpected{UpdateError::invalid_asset};
      if (!file.contains(':')) file.insert(0, endpoint.substr(0, endpoint.rfind('/') + 1));
      auto target = url(file);
      if (!target || target->origin != base->origin) return std::unexpected{UpdateError::invalid_asset};
    }
    if (m.game.url == m.config.url || m.game.url == m.archiver.url || m.config.url == m.archiver.url)
      return std::unexpected{UpdateError::invalid_asset};
  }
  return m;
}

auto verify(std::string_view bytes, std::string_view signature, std::string_view public_key) -> bool {
  if (bytes.size() > limit::max_update_manifest_bytes || signature.size() != 64 || public_key.size() != 128)
    return false;

  struct Blob {
    BCRYPT_ECCKEY_BLOB    header;
    std::array<UCHAR, 64> xy{};
  };

  static_assert(std::is_standard_layout_v<Blob>);
  static_assert(sizeof(Blob) == sizeof(BCRYPT_ECCKEY_BLOB) + 64);
  Blob blob{
    .header = {BCRYPT_ECDSA_PUBLIC_P256_MAGIC, 32}
  };

  for (unsigned i = 0; i < 64; ++i) {
    auto hi = digits.find(public_key[2uz * i]), lo = digits.find(public_key[2uz * i + 1]);
    if (hi == digits.npos || lo == digits.npos) return false;
    blob.xy[i] = static_cast<UCHAR>(hi * 16 + lo);
  }
  Hash        hash;
  Digest      digest{};
  std::string payload(bytes);
  if (!hash.add(payload) || !hash.finish(digest)) return false;
  BCRYPT_KEY_HANDLE key{};
  if (
    BCryptImportKeyPair(
      BCRYPT_ECDSA_P256_ALG_HANDLE,
      nullptr,
      BCRYPT_ECCPUBLIC_BLOB,
      &key,
      reinterpret_cast<PUCHAR>(&blob),
      sizeof(blob),
      0
    )
  )
    return false;
  std::array<UCHAR, 64> sig{};
  std::ranges::copy(std::as_bytes(std::span(signature)), std::as_writable_bytes(std::span(sig)).begin());
  auto status = BCryptVerifySignature(key, nullptr, digest.data(), 32, sig.data(), 64, 0);
  BCryptDestroyKey(key);
  return status == 0;
}

namespace {
struct Http {
  HMODULE dll = LoadLibraryExW(L"winhttp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);

  template<class T>
  auto function(char const* name) const -> T {
    // FARPROC carries an untyped SDK entry point. Cast to the exact imported signature.
    // NOLINTNEXTLINE(bugprone-bitwise-pointer-cast)
    return dll ? std::bit_cast<T>(GetProcAddress(dll, name)) : nullptr;
  }

  decltype(&WinHttpOpen)              open_stream  = function<decltype(&WinHttpOpen)>("WinHttpOpen");
  decltype(&WinHttpConnect)           connect      = function<decltype(&WinHttpConnect)>("WinHttpConnect");
  decltype(&WinHttpOpenRequest)       open_request = function<decltype(&WinHttpOpenRequest)>("WinHttpOpenRequest");
  decltype(&WinHttpSetTimeouts)       set_timeouts = function<decltype(&WinHttpSetTimeouts)>("WinHttpSetTimeouts");
  decltype(&WinHttpSetOption)         set_option   = function<decltype(&WinHttpSetOption)>("WinHttpSetOption");
  decltype(&WinHttpSetStatusCallback) set_status_callback =
    function<decltype(&WinHttpSetStatusCallback)>("WinHttpSetStatusCallback");
  decltype(&WinHttpSendRequest)     send_request = function<decltype(&WinHttpSendRequest)>("WinHttpSendRequest");
  decltype(&WinHttpReceiveResponse) receive_response =
    function<decltype(&WinHttpReceiveResponse)>("WinHttpReceiveResponse");
  decltype(&WinHttpQueryHeaders) query_headers = function<decltype(&WinHttpQueryHeaders)>("WinHttpQueryHeaders");
  decltype(&WinHttpReadData)     read_data     = function<decltype(&WinHttpReadData)>("WinHttpReadData");
  decltype(&WinHttpCloseHandle)  close_handle  = function<decltype(&WinHttpCloseHandle)>("WinHttpCloseHandle");

  auto ready() const -> bool {
    return open_stream
        && connect
        && open_request
        && set_timeouts
        && set_option
        && set_status_callback
        && send_request
        && receive_response
        && query_headers
        && read_data
        && close_handle;
  }
};

struct Connection {
  Http const& api;
  HINTERNET   handle;

  ~Connection() {
    if (handle) api.close_handle(handle);
  }
};

// One cancellation domain per probe or download. Both racing requests may
// wait at once. Keep event payloads local and wake both predicates on cancel.
// WinHTTP owns the callback threads. The synchronous caller joins its peer
// and closes every request before the group can go out of scope.
struct RequestGroup {
  std::mutex              mutex;
  std::condition_variable changed;
  bool                    stopped{};

  [[nodiscard]] auto stop_requested() -> bool {
    std::scoped_lock guard{mutex};
    return stopped;
  }

  auto request_stop() noexcept -> void {
    std::scoped_lock guard{mutex};
    stopped = true;
    changed.notify_all();
  }
};

struct Completion {
  RequestGroup& group;
  DWORD         event{}, length{};
  bool          closed{};

  // The argument types and order are fixed by the callback ABI.
  // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
  static auto CALLBACK notify(HINTERNET, DWORD_PTR opaque, DWORD status, void*, DWORD size) noexcept -> void {
    if (!opaque) return;
    // Win32 passes the original pointer through a pointer-sized integer.
    // NOLINTNEXTLINE(performance-no-int-to-ptr)
    auto&            self = *reinterpret_cast<Completion*>(opaque);
    std::scoped_lock guard{self.group.mutex};
    if (status == WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING) self.closed = true;
    else {
      self.event  = status;
      self.length = size;
    }
    self.group.changed.notify_all();
  }

  enum class Failure : std::uint8_t { cancelled, timeout, request };

  [[nodiscard]] auto wait(DWORD expected, std::chrono::milliseconds timeout) -> std::expected<DWORD, Failure> {
    std::unique_lock guard{group.mutex};
    if (!group.changed.wait_for(guard, timeout, [&] { return event || group.stopped; }))
      return std::unexpected{Failure::timeout};
    if (group.stopped) return std::unexpected{Failure::cancelled};
    if (std::exchange(event, 0) != expected) return std::unexpected{Failure::request};
    return length;
  }
};

auto winhttp() -> Http const& {
  static Http const api;
  return api;
}

// WinHTTP retains per-session resources. Share a session within each proxy policy,
// but keep timeouts, callbacks, cancellation and file buffers local to each request.
auto session(bool secure) -> HINTERNET {
  auto open = [](DWORD policy) {
    return winhttp().open_stream(L"Danmakufu-NC/" DNC_ENGINE_VERSION, policy, nullptr, nullptr, WINHTTP_FLAG_ASYNC);
  };
  if (secure) {
    static Connection online{winhttp(), open(WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY)};
    return online.handle;
  }
  static Connection loopback{winhttp(), open(WINHTTP_ACCESS_TYPE_NO_PROXY)};
  return loopback.handle;
}

template<class Consume>
auto request(std::string_view address, std::uint64_t limit, RequestGroup& stop, bool binary, Consume consume) -> bool {
  auto parsed = url(address);
  if (!parsed || stop.stop_requested()) return false;
  static Http const& api = winhttp();
  if (!api.ready()) return false;
  auto shared = session(parsed->secure);
  if (!shared) return false;
  int  timeout = binary ? 15000 : 3000;
  auto host = text::from_utf8(parsed->host), path = text::from_utf8(parsed->path);
  if (!host || !path) return false;
  Connection connection{api, api.connect(shared, host->c_str(), parsed->port, 0)};
  if (!connection.handle) return false;
  std::string buffer(32768, '\0');
  Completion  state{.group = stop};
  auto const  req = api.open_request(
    connection.handle, L"GET", path->c_str(), nullptr, nullptr, nullptr, parsed->secure ? WINHTTP_FLAG_SECURE : 0
  );
  if (!req) return false;

  struct Pending {
    HINTERNET   handle;
    Completion& state;
    bool        registered{};

    ~Pending() {
      api.close_handle(handle);
      // Async callbacks can outlive close_handle. Keep the buffer and context alive
      // through the final HANDLE_CLOSING notification, including on cancellation.
      if (registered) {
        std::unique_lock guard{state.group.mutex};
        state.group.changed.wait(guard, [&] { return state.closed; });
      }
    }
  } pending{req, state};

  DWORD redirect =
    parsed->secure ? WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP : WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
  DWORD_PTR ctx     = reinterpret_cast<DWORD_PTR>(&state);
  DWORD     disable = WINHTTP_DISABLE_COOKIES;
  if (
    !api.set_timeouts(req, 2000, 2000, 3000, timeout)
    || !api.set_option(req, WINHTTP_OPTION_DISABLE_FEATURE, &disable, sizeof(disable))
    || !api.set_option(req, WINHTTP_OPTION_REDIRECT_POLICY, &redirect, sizeof(redirect))
    || !api.set_option(req, WINHTTP_OPTION_CONTEXT_VALUE, &ctx, sizeof(ctx))
  )
    return false;
  if (
    api.set_status_callback(
      req, Completion::notify, WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING, 0
    )
    == WINHTTP_INVALID_STATUS_CALLBACK
  )
    return false;
  pending.registered = true;
  if (
    stop.stop_requested()
    || !api.send_request(req, nullptr, 0, nullptr, 0, 0, ctx)
    || !state.wait(WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE, std::chrono::milliseconds{5000})
    || !api.receive_response(req, nullptr)
    || !state.wait(WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE, std::chrono::milliseconds{timeout})
  )
    return false;
  DWORD code{}, size = sizeof(code);
  if (
    !api.query_headers(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &size, nullptr)
    || code != 200
  )
    return false;
  auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(binary ? 900 : 4);
  while (!stop.stop_requested() && std::chrono::steady_clock::now() < deadline) {
    if (!api.read_data(req, buffer.data(), static_cast<DWORD>(buffer.size()), nullptr)) return false;
    auto const completed = state.wait(WINHTTP_CALLBACK_STATUS_READ_COMPLETE, std::chrono::milliseconds{timeout});
    if (!completed) return false;
    auto const n = *completed;
    if (!n) return !binary || !limit;
    if (n > limit || !consume(std::span(buffer.data(), n))) return false;
    limit -= n;
  }
  return false;
}

struct ManifestSource {
  std::string_view endpoint, key;
};

auto fetch_manifest(ManifestSource source, RequestGroup& stop) -> ManifestResult {
  auto const [endpoint, key] = source;
  if (!endpoint.ends_with("/manifest.json") || !url(endpoint)) return std::unexpected{UpdateError::invalid_url};
  auto        signature_url = std::string(endpoint.substr(0, endpoint.size() - 4)) + "sig";
  std::string body, signature;
  if (!request(endpoint, limit::max_update_manifest_bytes, stop, false, [&](auto data) {
    body.append(data.data(), data.size());
    return true;
  }) || !request(signature_url, 64, stop, false, [&](auto data) {
    signature.append(data.data(), data.size());
    return true;
  }))
    return std::unexpected{stop.stop_requested() ? UpdateError::cancelled : UpdateError::transport};
  if (!verify(body, signature, key)) return std::unexpected{UpdateError::signature};
  return parse({.json = body, .endpoint = endpoint});
}
}  // namespace

auto probe(std::string_view endpoints, std::string_view key, std::stop_token stop) -> ManifestResult {
  if (stop.stop_requested()) return std::unexpected{UpdateError::cancelled};
  if (key.size() != 128 || key.find_first_not_of(digits) != key.npos) return std::unexpected{UpdateError::invalid_key};
  ManifestResult     result{std::unexpected{UpdateError::transport}};
  std::mutex         lock;
  RequestGroup       cancel;
  std::stop_callback on_stop(stop, [&] { cancel.request_stop(); });
  auto               race = [&](std::string_view endpoint, std::string_view alternate, bool primary) {
    auto candidate = fetch_manifest({.endpoint = endpoint, .key = key}, cancel);
    if (!candidate) {
      // Preserve the primary endpoint's diagnostic if both attempts fail.
      if (primary) {
        std::scoped_lock guard{lock};
        if (!result) result = std::unexpected{candidate.error()};
      }
      return;
    }
    if (stop.stop_requested()) return;
    // The alternate supplies bytes only. Never change the approved version, size or digest.
    if (candidate->has_target() && alternate.ends_with("/manifest.json") && url(alternate) && alternate != endpoint) {
      auto base   = endpoint.substr(0, endpoint.rfind('/') + 1);
      auto mirror = alternate.substr(0, alternate.rfind('/') + 1);
      for (auto asset: {&candidate->game, &candidate->config, &candidate->archiver}) {
        if (asset->url.empty()) continue;
        auto path = std::string_view(asset->url);
        path.remove_prefix(path.starts_with(base) ? base.size() : path.rfind('/') + 1);
        asset->mirror = std::string(mirror) + std::string(path);
      }
    }
    {
      std::scoped_lock guard{lock};
      if (result || stop.stop_requested()) return;
      result = std::move(candidate);
    }
    cancel.request_stop();
  };
  auto         split = endpoints.find(';');
  std::jthread other;
  auto         first  = endpoints.substr(0, split);
  auto         second = split == endpoints.npos ? std::string_view{} : endpoints.substr(split + 1);
  if (!second.empty())
    other = std::jthread{[&] {
      SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
      race(second, first, false);
    }};
  race(first, second, true);
  if (other.joinable()) other.join();
  if (stop.stop_requested()) return std::unexpected{UpdateError::cancelled};
  return result;
}

namespace {
struct File {
  HANDLE handle;

  ~File() {
    if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
  }
};

auto physical(Path const& path) -> io::Path { return io::extended_path(path.native()); }

auto transfer(Path const& dest, Asset const& asset, std::stop_token const& stop, Progress* progress) -> bool {
  if (stop.stop_requested()) return false;
  File file{CreateFileW(physical(dest).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr)};
  if (file.handle == INVALID_HANDLE_VALUE) return false;
  auto start   = progress ? progress->bytes.load() : 0;
  auto attempt = [&](std::string_view address) {
    Hash   hash;
    Digest digest{};
    auto   write = [&](std::span<char> data) {
      DWORD n{};
      if (
        !hash.add(data)
        || !WriteFile(file.handle, data.data(), static_cast<DWORD>(data.size()), &n, nullptr)
        || n != data.size()
      )
        return false;
      if (progress) progress->bytes.fetch_add(n, std::memory_order_relaxed);
      return true;
    };
    RequestGroup       transfer;
    std::stop_callback interrupt{stop, [&] { transfer.request_stop(); }};
    if (!request(address, asset.size, transfer, true, write) || !hash.finish(digest)) return false;
    std::string hex;
    for (auto byte: digest) {
      hex += digits[static_cast<unsigned>(byte) >> 4u];
      hex += digits[static_cast<unsigned>(byte) & 15u];
    }
    return !stop.stop_requested() && hex == asset.sha256 && FlushFileBuffers(file.handle);
  };
  if (attempt(asset.url)) return true;
  if (stop.stop_requested() || asset.mirror.empty()) return false;
  if (!SetFilePointerEx(file.handle, {}, nullptr, FILE_BEGIN) || !SetEndOfFile(file.handle)) return false;
  if (progress) progress->bytes.store(start);
  return attempt(asset.mirror);
}

auto absent(Path const& file) -> bool {
  auto const name = physical(file);
  return GetFileAttributesW(name.c_str()) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND;
}

constexpr auto archiver_name = L"dnc_archiver.exe";
constexpr auto game_name     = L"dnc.exe";
constexpr auto config_name   = L"dnc_config.exe";

auto supported_executable(std::filesystem::path const& path) -> bool {
  auto const name = path.filename();
  return CompareStringOrdinal(name.c_str(), -1, game_name, -1, TRUE) == CSTR_EQUAL
      || CompareStringOrdinal(name.c_str(), -1, config_name, -1, TRUE) == CSTR_EQUAL;
}

auto marked(io::Path const& path) -> bool {
  auto file{io::File::reader(path)};
  if (!file) return false;
  auto             read{[&](std::uint64_t pos, auto& item) {
    return file->read_exact(pos, std::as_writable_bytes(std::span{&item, 1})).has_value();
  }};
  IMAGE_DOS_HEADER dos{};
  if (!read(0, dos) || dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < 0) return false;
  IMAGE_NT_HEADERS64 nt{};
  auto const         start{static_cast<std::uint64_t>(dos.e_lfanew)};
  if (
    !read(start, nt)
    || nt.Signature != IMAGE_NT_SIGNATURE
    || nt.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC
    || nt.FileHeader.SizeOfOptionalHeader != sizeof(nt.OptionalHeader)
    || nt.OptionalHeader.NumberOfRvaAndSizes <= IMAGE_DIRECTORY_ENTRY_RESOURCE
    || nt.FileHeader.NumberOfSections > 96
  )
    return false;
  auto const resources{nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_RESOURCE]};
  for (unsigned i{}; i < nt.FileHeader.NumberOfSections; ++i) {
    IMAGE_SECTION_HEADER section{};
    if (!read(start + sizeof nt + i * sizeof section, section)) return false;
    if (resources.VirtualAddress < section.VirtualAddress) continue;
    auto const delta{resources.VirtualAddress - section.VirtualAddress};
    if (delta >= section.SizeOfRawData || resources.Size > section.SizeOfRawData - delta) continue;
    auto const    base{static_cast<std::uint64_t>(section.PointerToRawData) + delta};
    auto          resource{[&](std::uint64_t pos, auto& item) {
      return pos + sizeof item <= resources.Size && read(base + pos, item);
    }};
    std::uint64_t offset{};
    for (auto const id: {10u, 32532u, 0u}) {
      IMAGE_RESOURCE_DIRECTORY dir{};
      if (!resource(offset, dir)) return false;
      offset += sizeof dir + dir.NumberOfNamedEntries * sizeof(IMAGE_RESOURCE_DIRECTORY_ENTRY);
      IMAGE_RESOURCE_DIRECTORY_ENTRY entry{};
      unsigned                       j{};
      for (; j < dir.NumberOfIdEntries; ++j) {
        if (!resource(offset + j * sizeof entry, entry)) return false;
        if (!id || entry.Name == id) break;
      }
      if (j == dir.NumberOfIdEntries || static_cast<bool>(entry.DataIsDirectory) != (id != 0)) return false;
      offset = entry.OffsetToData & 0x7fffffffu;
    }
    constexpr std::string_view      marker{"DNC_ARCHIVER_BAN_43_32532_v1"};
    std::array<char, marker.size()> bytes{};
    IMAGE_RESOURCE_DATA_ENTRY       data{};
    return resource(offset, data)
        && data.Size == bytes.size()
        && data.OffsetToData >= resources.VirtualAddress
        && resource(data.OffsetToData - resources.VirtualAddress, bytes)
        && std::string_view{bytes} == marker;
  }
  return false;
}

auto archiver_identity(Path const& file) -> bool {
  auto const path{physical(file)};
  auto const attrs{GetFileAttributesW(path.c_str())};
  if (
    attrs == INVALID_FILE_ATTRIBUTES
    || (attrs & (DWORD{FILE_ATTRIBUTE_DIRECTORY} | DWORD{FILE_ATTRIBUTE_REPARSE_POINT}))
  )
    return false;
  if (marked(path)) return true;
  auto const length{GetFileVersionInfoSizeExW(FILE_VER_GET_NEUTRAL, path.c_str(), nullptr)};
  if (!length || length > (1u << 20u)) return false;
  std::vector<std::byte> info(length);
  if (!GetFileVersionInfoExW(FILE_VER_GET_NEUTRAL, path.c_str(), 0, length, info.data())) return false;
  void* translations{};
  UINT  count{};
  if (!VerQueryValueW(info.data(), L"\\VarFileInfo\\Translation", &translations, &count)) return false;
  auto const* words{static_cast<WORD const*>(translations)};
  for (auto i{0uz}; i + 1 < count / sizeof(WORD); i += 2) {
    auto       field{[&](std::wstring_view key) -> std::wstring_view {
      auto const name{std::format(L"\\StringFileInfo\\{:04X}{:04X}\\{}", words[i], words[i + 1], key)};
      void*      data{};
      UINT       size{};
      if (!VerQueryValueW(info.data(), name.c_str(), &data, &size) || !size) return {};
      return {static_cast<wchar_t const*>(data), size - 1};
    }};
    auto const internal{field(L"InternalName")};
    if (field(L"CompanyName") == L"BAN_43_32532" && (internal == L"dnc_archiver" || internal == L"dnc_archive"))
      return true;
  }
  return false;
}

auto saved_copy(Path const& path) -> bool {
  auto const stem{io::utf8_path(path.stem().native())};
  auto const pos{stem.rfind(" v")};
  if (pos == std::string::npos) return false;
  auto suffix{std::string_view{stem}.substr(pos + 2)};
  if (auto const index{suffix.find(" (")}; index != suffix.npos && suffix.ends_with(')')) {
    auto const number{suffix.substr(index + 2, suffix.size() - index - 3)};
    if (number.empty() || number.find_first_not_of("0123456789") != number.npos) return false;
    suffix = suffix.substr(0, index);
  }
  return version(suffix).has_value();
}

struct Stage {
  Path folder;

  explicit Stage(Path const& root) {
    std::uint64_t nonce{};
    if (BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(&nonce), sizeof(nonce), BCRYPT_USE_SYSTEM_PREFERRED_RNG))
      return;
    auto candidate = root / std::format(L"dnc_update_{:016x}", nonce);
    if (CreateDirectoryW(physical(candidate).c_str(), nullptr)) folder = std::move(candidate);
  }

  ~Stage() {
    if (folder.empty()) return;
    DeleteFileW(physical(folder / game_name).c_str());
    DeleteFileW(physical(folder / config_name).c_str());
    DeleteFileW(physical(folder / archiver_name).c_str());
    RemoveDirectoryW(physical(folder).c_str());
  }
};
}  // namespace

auto find_installed_archiver(Path const& root) -> std::optional<Path> {
  std::optional<Path> result;
  std::error_code     error;
  for (std::filesystem::directory_iterator it{root, error}, end; !error && it != end; it.increment(error)) {
    auto const& path{it->path()};
    if (
      CompareStringOrdinal(path.extension().c_str(), -1, L".exe", -1, TRUE) != CSTR_EQUAL
      || supported_executable(path)
      || saved_copy(path)
      || !archiver_identity(path)
    )
      continue;
    if (result) return {};
    result = path;
  }
  if (error) return {};
  return result;
}

auto cleanup(Path const& root) -> void {
  if (auto file{find_installed_archiver(root)}) {
    auto backup{*file};
    backup += L".old";
    if (archiver_identity(backup)) DeleteFileW(physical(backup).c_str());
  }
  for (auto const name: {game_name, config_name}) {
    auto       file       = physical(root / name);
    auto const attributes = GetFileAttributesW(file.c_str());
    // A failed rollback can leave the backup as the only remaining image.
    if (
      attributes == INVALID_FILE_ATTRIBUTES
      || (attributes & (DWORD{FILE_ATTRIBUTE_DIRECTORY} | DWORD{FILE_ATTRIBUTE_REPARSE_POINT}))
    )
      continue;
    file += L".old";
    DeleteFileW(file.c_str());
  }
}

auto repair(Path const& root, Manifest const& release, std::stop_token const& stop) -> bool {
  auto target = root / config_name;
  if (!release.has_target() || release.tag != current_version() || !absent(target)) return false;
  Stage stage(root);
  auto  file = stage.folder / config_name;
  return !stage.folder.empty()
      && transfer(file, release.config, stop, nullptr)
      && !stop.stop_requested()
      && MoveFileExW(physical(file).c_str(), physical(target).c_str(), MOVEFILE_WRITE_THROUGH);
}

namespace {
auto download_to(Path const& folder, Manifest const& release, Progress& progress, bool include_archiver) -> bool {
  if (!release.has_target()) return false;
  auto token{progress.cancel.get_token()};
  return transfer(folder / game_name, release.game, token, &progress)
      && transfer(folder / config_name, release.config, token, &progress)
      && (!include_archiver || transfer(folder / archiver_name, release.archiver, token, &progress));
}
}  // namespace

auto download(Path const& folder, Manifest const& release, Progress& progress) -> bool {
  return download_to(
    folder, release, progress, release.has_archiver() && find_installed_archiver(folder.parent_path()).has_value()
  );
}

namespace {
struct Replacement {
  Path live, saved, incoming;
  bool existed{};

  Replacement(Path const& root, Path const& stage, std::wstring_view name, bool keep):
    live(root / name), saved(live), incoming(stage / name) {
    if (!keep) saved += L".old";
    else {
      auto base = live.stem().native() + L" v" + text::from_utf8(current_version()).value_or(std::wstring{});
      saved     = root / (base + L".exe");
      for (int i = 2; i <= 100 && !absent(saved); ++i) saved = root / (base + std::format(L" ({}).exe", i));
    }
    live     = physical(live);
    saved    = physical(saved);
    incoming = physical(incoming);
  }

  auto apply() -> bool {
    existed = !absent(live);
    if (existed) {
      auto attrs = GetFileAttributesW(live.c_str());
      if ((attrs & (DWORD{FILE_ATTRIBUTE_DIRECTORY} | DWORD{FILE_ATTRIBUTE_REPARSE_POINT})) || !absent(saved))
        return false;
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

  auto rollback() const -> void {
    if (!existed) DeleteFileW(live.c_str());
    else if (!MoveFileExW(saved.c_str(), live.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
      OutputDebugStringW(L"DNC: rollback failed, retain the backup.\n");
  }
};
}  // namespace

auto install(Path const& root, Path const& folder, bool keep, std::function_ref<bool()> launch, RestartHooks hooks)
  -> bool {
  Replacement                game(root, folder, game_name, keep), config(root, folder, config_name, keep);
  std::optional<Replacement> tool;
  if (!absent(folder / archiver_name)) {
    auto const installed{find_installed_archiver(root)};
    if (!installed || !archiver_identity(folder / archiver_name)) return false;
    tool.emplace(root, folder, installed->filename().native(), keep);
    tool->incoming = physical(folder / archiver_name);
  }
  if (!config.apply()) return false;
  if (tool && (!archiver_identity(tool->live) || !tool->apply())) {
    config.rollback();
    return false;
  }
  bool const applied{game.apply()};
  if (applied) {
    hooks.before_restart();
    if (launch()) return true;
    game.rollback();
  }
  if (tool) tool->rollback();
  config.rollback();
  if (applied) hooks.after_restart_failure();
  return false;
}

namespace {
using Label = std::array<std::string_view, 3>;

auto localized(Label const& labels, int language) -> std::wstring {
  auto value = text::from_utf8(labels[static_cast<std::size_t>(language)]);
  return value ? std::move(*value) : std::wstring{};
}

constexpr Label titles{"dnc Update", "dnc 更新", "dnc 更新"};
constexpr Label accept{"Download && Update", "下载并更新", "ダウンロードして更新"};
constexpr Label ignore{"Skip This Version", "忽略此版本", "このバージョンをスキップ"};
constexpr Label later{"Later", "稍后", "後で"};
constexpr Label automatic{"Check for updates on startup", "启动时检查更新", "起動時に更新を確認"};
constexpr Label preserve{"Keep previous version", "保留旧版", "旧バージョンを残す"};
constexpr Label downloading{"Downloading update", "正在下载更新", "更新をダウンロード中"};
constexpr Label cancel_label{"Cancel", "取消", "キャンセル"};
constexpr Label failed{
  "Update failed. Please retry later.",
  "更新失败，请稍后重试。",
  "更新に失敗しました。後でもう一度お試しください。"
};
constexpr Label save_error{"Could not save update preferences.", "无法保存更新设置。", "更新設定を保存できません。"};
constexpr Label manual_heading{"Manual download required", "请手动下载新版本", "手動ダウンロードが必要です"};
constexpr std::array<std::string_view, 3> manual_body{
  "This release does not include a matching automatic download target for this installation.\n\n"
  "Please download the latest release manually from either website:\n"
  "<a "
  "href=\"https://github.com/BAN-43-32532/danmakufu-nc/releases/latest\">https://github.com/BAN-43-32532/danmakufu-nc/"
  "releases/latest</a>\n"
  "<a href=\"https://lenen.vip/dnc\">https://lenen.vip/dnc</a>",
  "该版本没有与当前安装匹配的自动下载目标。\n\n"
  "请前往以下任一网站手动下载最新版本：\n"
  "<a "
  "href=\"https://github.com/BAN-43-32532/danmakufu-nc/releases/latest\">https://github.com/BAN-43-32532/danmakufu-nc/"
  "releases/latest</a>\n"
  "<a href=\"https://lenen.vip/dnc\">https://lenen.vip/dnc</a>",
  "このリリースには現在の環境に一致する自動ダウンロード対象がありません。\n\n"
  "以下のいずれかのサイトから最新版を手動でダウンロードしてください：\n"
  "<a "
  "href=\"https://github.com/BAN-43-32532/danmakufu-nc/releases/latest\">https://github.com/BAN-43-32532/danmakufu-nc/"
  "releases/latest</a>\n"
  "<a href=\"https://lenen.vip/dnc\">https://lenen.vip/dnc</a>"
};
constexpr std::array<std::string_view, 3> manual_plain{
  "This release does not include a matching automatic download target for this installation.\n\n"
  "Please download the latest release manually from either website:\n"
  "https://github.com/BAN-43-32532/danmakufu-nc/releases/latest\nhttps://lenen.vip/dnc",
  "该版本没有与当前安装匹配的自动下载目标。\n\n"
  "请前往以下任一网站手动下载最新版本：\n"
  "https://github.com/BAN-43-32532/danmakufu-nc/releases/latest\nhttps://lenen.vip/dnc",
  "このリリースには現在の環境に一致する自動ダウンロード対象がありません。\n\n"
  "以下のいずれかのサイトから最新版を手動でダウンロードしてください：\n"
  "https://github.com/BAN-43-32532/danmakufu-nc/releases/latest\nhttps://lenen.vip/dnc"
};
constexpr Label close_label{"Close", "关闭", "閉じる"};
constexpr int   fetch_id = 101, skip_id = 102, later_id = 103, keep_id = 104;

auto task_dialog() {
  static auto library = LoadLibraryExW(L"comctl32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  static auto show =
    // FARPROC carries an untyped SDK entry point. Cast to the exact imported signature.
    // NOLINTNEXTLINE(bugprone-bitwise-pointer-cast)
    library ? std::bit_cast<decltype(&TaskDialogIndirect)>(GetProcAddress(library, "TaskDialogIndirect")) : nullptr;
  return show;
}

auto allowed_download_url(std::wstring_view target) noexcept -> bool {
  return target == download_site_lenen || target == download_site_github;
}

auto CALLBACK manual_callback(HWND dialog, UINT event, WPARAM, LPARAM lparam, LONG_PTR) -> HRESULT {
  if (event == TDN_HYPERLINK_CLICKED && lparam) {
    // Win32 passes the original pointer through a pointer-sized integer.
    // NOLINTNEXTLINE(performance-no-int-to-ptr)
    auto const href = reinterpret_cast<LPCWSTR>(lparam);
    if (allowed_download_url(href)) ShellExecuteW(dialog, L"open", href, nullptr, nullptr, SW_SHOWNORMAL);
  }
  return S_OK;
}
}  // namespace

auto DeleteFont::operator()(void* font) const noexcept -> void { DeleteObject(font); }

auto message_font(unsigned dpi) -> MessageFont {
  NONCLIENTMETRICSW metrics{};
  metrics.cbSize = sizeof(metrics);
  using Query    = BOOL(WINAPI*)(UINT, UINT, PVOID, UINT, UINT);
  auto const address =
    std::bit_cast<std::uintptr_t>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "SystemParametersInfoForDpi"));
  auto const query = std::bit_cast<Query>(address);
  if (
    (!query || !query(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi))
    && !SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0)
  )
    return {};
  return MessageFont{CreateFontIndirectW(&metrics.lfMessageFont)};
}

namespace {
struct Question {
  int         language;
  bool        show_keep{true};
  HWND        keep{};
  bool        checked{true};
  MessageFont font{};
};

auto CALLBACK question_callback(HWND dialog, UINT event, WPARAM, LPARAM, LONG_PTR opaque) -> HRESULT {
  // Win32 passes the original pointer through a pointer-sized integer.
  // NOLINTNEXTLINE(performance-no-int-to-ptr)
  auto& question = *reinterpret_cast<Question*>(opaque);
  if (event == TDN_CREATED && question.show_keep) {
    // Some ComCtl32 versions draw verification via DirectUI without a child HWND.
    // Use a dedicated footer row so both options stay independently accessible.
    RECT client{};
    GetClientRect(dialog, &client);
    auto const dpi = static_cast<int>(GetDpiForWindow(dialog));
    question.font  = message_font(static_cast<unsigned>(dpi));
    LOGFONTW info{};
    if (question.font) GetObjectW(question.font.get(), sizeof(info), &info);
    int const x = MulDiv(14, dpi, 96);
    int const h = std::ranges::max(MulDiv(22, dpi, 96), static_cast<int>(std::abs(info.lfHeight)) + MulDiv(6, dpi, 96));
    auto      preserve_text = localized(preserve, question.language);
    question.keep           = CreateWindowExW(
      WS_EX_TRANSPARENT,
      L"Button",
      preserve_text.c_str(),
      WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
      x,
      client.bottom - h - MulDiv(7, dpi, 96),
      client.right - 2 * x,
      h,
      dialog,
      // A child control ID is passed in the HMENU slot of CreateWindowExW.
      // NOLINTNEXTLINE(performance-no-int-to-ptr)
      reinterpret_cast<HMENU>(INT_PTR(keep_id)),
      GetModuleHandleW(nullptr),
      nullptr
    );
    if (question.font) SendMessageW(question.keep, WM_SETFONT, reinterpret_cast<WPARAM>(question.font.get()), TRUE);
    SetWindowPos(question.keep, HWND_TOP, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE);
    SendMessageW(question.keep, BM_SETCHECK, question.checked ? BST_CHECKED : BST_UNCHECKED, 0);
  } else if (event == TDN_DESTROYED) {
    question.font.reset();
  } else if (event == TDN_BUTTON_CLICKED && question.keep) {
    question.checked = SendMessageW(question.keep, BM_GETCHECK, 0, 0) == BST_CHECKED;
  }
  return S_OK;
}
}  // namespace

auto prompt(SDL_Window* owner, Manifest const& release, int language, bool keep) -> Choice {
  language  = std::ranges::clamp(language, 0, 2);
  auto show = task_dialog();
  if (!show) return {};
  auto versions = text::from_utf8(std::format("dnc v{} → v{}", current_version(), release.tag));
  auto notes    = text::from_utf8(release.notes[language].empty() ? release.notes[0] : release.notes[language]);
  if (!versions || !notes) return {};
  auto             title = localized(titles, language), accept_text = localized(accept, language),
                   ignore_text = localized(ignore, language), later_text = localized(later, language),
                   automatic_text = localized(automatic, language);
  auto             buttons        = std::to_array<TASKDIALOG_BUTTON>({
    {fetch_id, accept_text.c_str()},
    { skip_id, ignore_text.c_str()},
    {later_id,  later_text.c_str()}
  });
  Question         question{.language = language, .show_keep = release.has_target(), .checked = keep};
  TASKDIALOGCONFIG dialog{};
  dialog.cbSize              = sizeof(dialog);
  dialog.hwndParent          = static_cast<HWND>(platform::native_window_handle(owner));
  dialog.dwFlags             = TDF_ALLOW_DIALOG_CANCELLATION | TDF_VERIFICATION_FLAG_CHECKED;
  dialog.cxWidth             = 330;
  dialog.pszWindowTitle      = title.c_str();
  dialog.pszMainInstruction  = versions->c_str();
  dialog.pszContent          = notes->c_str();
  dialog.pszVerificationText = automatic_text.c_str();
  if (question.show_keep) dialog.pszFooter = L"\u00a0\n\u00a0";
  dialog.cButtons       = 3;
  dialog.pButtons       = buttons.data();
  dialog.nDefaultButton = later_id;
  dialog.pfCallback     = question_callback;
  dialog.lpCallbackData = reinterpret_cast<LONG_PTR>(&question);
  int  selected{};
  BOOL check = TRUE;
  if (FAILED(show(&dialog, &selected, nullptr, &check))) return {};
  return {
    selected == fetch_id  ? Choice::fetch
    : selected == skip_id ? Choice::skip
                          : Choice::later,
    check != FALSE,
    question.checked
  };
}

auto prompt_manual(SDL_Window* owner, Manifest const& release, int language) -> void {
  language         = std::ranges::clamp(language, 0, 2);
  auto       hwnd  = static_cast<HWND>(platform::native_window_handle(owner));
  auto       show  = task_dialog();
  auto const index = static_cast<std::size_t>(language);
  auto const body  = text::from_utf8(manual_body[index]);
  auto const plain = text::from_utf8(manual_plain[index]);
  if (!plain) return;
  auto const title = localized(titles, language), close_text = localized(close_label, language);
  auto const instruction = text::from_utf8(std::format("{} — dnc v{}", manual_heading[index], release.tag))
                             .value_or(localized(manual_heading, language));
  if (!show || !body) {
    MessageBoxW(hwnd, plain->c_str(), title.c_str(), MB_OK | MB_ICONINFORMATION);
    return;
  }
  TASKDIALOG_BUTTON button{IDOK, close_text.c_str()};
  TASKDIALOGCONFIG  dialog{};
  dialog.cbSize             = sizeof(dialog);
  dialog.hwndParent         = hwnd;
  dialog.dwFlags            = TDF_ALLOW_DIALOG_CANCELLATION | TDF_ENABLE_HYPERLINKS;
  dialog.cxWidth            = 340;
  dialog.pszWindowTitle     = title.c_str();
  dialog.pszMainInstruction = instruction.c_str();
  dialog.pszContent         = body->c_str();
  dialog.cButtons           = 1;
  dialog.pButtons           = &button;
  dialog.nDefaultButton     = IDOK;
  dialog.pfCallback         = manual_callback;
  if (FAILED(show(&dialog, nullptr, nullptr, nullptr)))
    MessageBoxW(hwnd, plain->c_str(), title.c_str(), MB_OK | MB_ICONINFORMATION);
}

auto manual_download_text(int language) noexcept -> std::string_view {
  auto const index = static_cast<std::size_t>(std::ranges::clamp(language, 0, 2));
  return manual_plain[index];
}

auto apply_choice(Options& options, std::string_view remote, Choice choice, std::function_ref<bool()> save) -> bool {
  if (choice.automatic && choice.action != Choice::skip) return true;
  if (!choice.automatic) options["auto_update"] = "0";
  if (choice.action == Choice::skip) options["ignored_update_version"] = remote;
  return save();
}

namespace {
auto percent(std::uint64_t bytes, std::uint64_t total) -> unsigned {
  if (!total) return 0;
  return static_cast<unsigned>(100.L * std::ranges::min(bytes, total) / total);
}
}  // namespace

auto format_transfer_progress(TransferMetrics m) -> std::string {
  constexpr double mb   = 1024. * 1024.;
  auto             line = std::format(
    "{:.2f} / {:.2f} MB ({}%)",
    static_cast<double>(m.bytes) / mb,
    static_cast<double>(m.total) / mb,
    percent(m.bytes, m.total)
  );
  if (auto rate = m.bytes_per_sec; rate && *rate >= 0 && std::isfinite(*rate))
    line += *rate < mb ? std::format("  {:.2f} KB/s", *rate / 1024.) : std::format("  {:.2f} MB/s", *rate / mb);
  return line;
}

namespace {
struct Transfer {
  std::function_ref<bool(Progress&)> runner;
  SpeedTracker                       tracker{};
  Manifest const&                    release;
  Progress                           progress{};
  std::atomic<bool>                  done{};
  bool                               verified{}, cancelled{}, finishing{};
  std::jthread                       worker{};
};

auto CALLBACK progress_callback(HWND window, UINT event, WPARAM button, LPARAM, LONG_PTR opaque) -> HRESULT {
  // Win32 passes the original pointer through a pointer-sized integer.
  // NOLINTNEXTLINE(performance-no-int-to-ptr)
  auto& t = *reinterpret_cast<Transfer*>(opaque);
  if (event == TDN_CREATED) {
    t.worker = std::jthread([&t] {
      t.verified = t.runner(t.progress);
      t.done.store(true);
    });
  } else if (event == TDN_TIMER) {
    auto total = t.release.game.size + t.release.config.size + t.release.archiver.size;
    auto bytes = t.progress.bytes.load();
    auto line  = text::from_utf8(
                   format_transfer_progress({.bytes = bytes, .total = total, .bytes_per_sec = t.tracker.sample(bytes)})
    )
                   .value_or(std::wstring{});
    SendMessageW(window, TDM_SET_ELEMENT_TEXT, TDE_CONTENT, reinterpret_cast<LPARAM>(line.c_str()));
    SendMessageW(window, TDM_SET_PROGRESS_BAR_POS, percent(bytes, total), 0);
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

auto restart(Path const& root, Path const& target) -> bool {
  STARTUPINFOW start{};
  start.cb = sizeof(start);
  PROCESS_INFORMATION process{};
  std::wstring        command = GetCommandLineW();
  if (!CreateProcessW(
        physical(root / target).c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &start, &process
      ))
    return false;
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  return true;
}
}  // namespace

auto show_error_dialog(SDL_Window* owner, int language, bool save_failed) -> void {
  language                 = std::ranges::clamp(language, 0, 2);
  auto             title   = localized(titles, language);
  auto             content = localized(save_failed ? save_error : failed, language);
  TASKDIALOGCONFIG d{};
  d.cbSize          = sizeof(d);
  d.hwndParent      = static_cast<HWND>(platform::native_window_handle(owner));
  d.pszWindowTitle  = title.c_str();
  d.pszMainIcon     = save_failed ? TD_WARNING_ICON : TD_ERROR_ICON;
  d.pszContent      = content.c_str();
  d.dwCommonButtons = TDCBF_OK_BUTTON;
  auto show         = task_dialog();
  if (!show || FAILED(show(&d, nullptr, nullptr, nullptr)))
    MessageBoxW(d.hwndParent, d.pszContent, d.pszWindowTitle, MB_OK | MB_ICONERROR);
}

auto show_download_dialog(
  SDL_Window*                        owner,
  Manifest const&                    release,
  int                                language,
  std::function_ref<bool(Progress&)> runner
) -> bool {
  language = std::ranges::clamp(language, 0, 2);
  Transfer          t{.runner = runner, .release = release};
  auto              title = localized(titles, language), instruction = localized(downloading, language),
                    cancel = localized(cancel_label, language);
  TASKDIALOG_BUTTON button{IDCANCEL, cancel.c_str()};
  TASKDIALOGCONFIG  d{};
  d.cbSize             = sizeof(d);
  d.hwndParent         = static_cast<HWND>(platform::native_window_handle(owner));
  d.pszWindowTitle     = title.c_str();
  d.pszMainInstruction = instruction.c_str();
  d.pszContent         = L"0%";
  d.dwFlags            = static_cast<unsigned>(TDF_SHOW_PROGRESS_BAR)
                       | static_cast<unsigned>(TDF_CALLBACK_TIMER)
                       | static_cast<unsigned>(TDF_ALLOW_DIALOG_CANCELLATION);
  d.cButtons           = 1;
  d.pButtons           = &button;
  d.pfCallback         = progress_callback;
  d.lpCallbackData     = reinterpret_cast<LONG_PTR>(&t);
  auto show            = task_dialog();
  if (!show || FAILED(show(&d, nullptr, nullptr, nullptr))) t.cancelled = true;
  t.progress.cancel.request_stop();
  if (t.worker.joinable()) t.worker.join();
  if (!t.cancelled && !t.verified) show_error_dialog(owner, language);
  return !t.cancelled && t.verified;
}

namespace {
auto run_update(
  SDL_Window*     owner,
  Path const&     root,
  Path const&     target,
  Manifest const& release,
  int             language,
  bool            keep,
  RestartHooks    hooks
) -> bool {
  Stage stage(root);
  if (!stage.folder.empty()) {
    auto                selected{release};
    std::optional<Path> installed;
    if (release.has_archiver()) installed = find_installed_archiver(root);
    if (!installed) selected.archiver = {};
    if (!show_download_dialog(owner, selected, language, [&](Progress& p) {
      return download_to(stage.folder, selected, p, selected.has_archiver());
    }))
      return false;
    if (installed && installed != find_installed_archiver(root)) return false;
    if (install(root, stage.folder, keep, [&] { return restart(root, target); }, hooks)) return true;
  }
  show_error_dialog(owner, language);
  return false;
}
}  // namespace

struct Check::State {
  Path              root;
  Path              target;
  Options&          options;
  Save              save;
  Manifest          found{};
  std::atomic<bool> ready{};
  Wake              wake{};
  std::jthread      worker;

  State(Path directory, Path executable, Options& settings, Save persist, Wake notifier):
    root(std::move(directory)),
    target(std::move(executable)),
    options(settings),
    save(std::move(persist)),
    wake{notifier} {}

  auto run(std::stop_token const& stop) -> void {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
    cleanup(root);
    if (pinned.empty()) {
      ready.store(true);
      if (wake) wake();
      return;
    }
    auto override_url = environment("DNC_UPDATE_ENDPOINTS");
    auto release      = probe(override_url.empty() ? defaults : std::string_view{override_url}, pinned, stop);
    if (stop.stop_requested()) return;
    if (!release) OutputDebugStringW(L"DNC: no verified update manifest available.\n");
    else if (release->tag == current_version()) repair(root, *release, stop);
    else if (newer({.candidate = release->tag, .current = current_version()})) found = std::move(*release);
    ready.store(true);
    if (wake) wake();
  }
};

Check::Check()  = default;
Check::~Check() = default;

auto Check::start(Options& options, Save save, Wake wake) -> void {
  std::wstring path(32768, L'\0');
  auto         length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
  if (!length || length >= path.size()) return;
  path.resize(length);
  auto exe = Path(path);
  if (!supported_executable(exe)) return;
  state_         = std::make_unique<State>(exe.parent_path(), exe.filename(), options, std::move(save), wake);
  state_->worker = std::jthread([state = state_.get()](std::stop_token const& stop) { state->run(stop); });
}

auto Check::active() const noexcept -> bool { return state_ != nullptr; }

auto Check::poll(SDL_Window* parent, bool initial, RestartHooks hooks) -> bool {
  if (!state_ || !state_->ready.load()) return false;
  auto  completed = std::move(state_);
  auto& s         = *completed;
  if (!initial || s.found.tag.empty()) return false;
  auto const& release = s.found;
  if (s.options.at("ignored_update_version") == release.tag) return false;
  auto& lang     = s.options.at("ui_language");
  int   language = lang == "zh-CN" ? 1 : lang == "ja" ? 2 : 0;
  auto  owner    = parent;
  auto  choice   = prompt(parent, release, language);
  if (!apply_choice(s.options, release.tag, choice, s.save)) show_error_dialog(owner, language, true);
  if (choice.action != Choice::fetch) return false;
  if (!release.has_target()) {
    prompt_manual(parent, release, language);
    return false;
  }
  return run_update(owner, s.root, s.target, release, language, choice.keep, hooks);
}

struct ManualCheck::State {
  Path                     root{}, target{};
  Manifest                 manifest{};
  std::atomic<ManualState> status{ManualState::checking};
  Wake                     wake{};
  std::jthread             worker{};

  auto run(std::stop_token const& stop) -> void {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
    cleanup(root);
    auto override_url = environment("DNC_UPDATE_ENDPOINTS");
    auto release      = pinned.empty()
                        ? ManifestResult{std::unexpected{UpdateError::invalid_key}}
                        : probe(override_url.empty() ? defaults : std::string_view{override_url}, pinned, stop);
    if (stop.stop_requested()) return;
    if (!release) status.store(ManualState::failed);
    else if (release->tag == current_version() || !newer({.candidate = release->tag, .current = current_version()})) {
      if (release->tag == current_version()) repair(root, *release, stop);
      status.store(ManualState::up_to_date);
    } else {
      manifest = std::move(*release);
      status.store(ManualState::available);
    }
    if (wake) wake();
  }
};

ManualCheck::ManualCheck()  = default;
ManualCheck::~ManualCheck() = default;

auto ManualCheck::begin(Wake wake) -> bool {
  std::wstring path(32768, L'\0');
  auto         length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
  if (!length || length >= path.size()) return false;
  path.resize(length);
  Path executable(path);
  if (!supported_executable(executable)) return false;
  state_         = std::make_unique<State>();
  state_->root   = executable.parent_path();
  state_->target = executable.filename();
  state_->wake   = wake;
  state_->worker = std::jthread([state = state_.get()](std::stop_token const& stop) { state->run(stop); });
  return true;
}

auto ManualCheck::state() const noexcept -> ManualState { return state_ ? state_->status.load() : ManualState::idle; }

auto ManualCheck::execute(SDL_Window* owner, Options& options, Save save, RestartHooks hooks) -> bool {
  if (state() != ManualState::available) return false;
  auto const& release  = state_->manifest;
  auto&       lang     = options.at("ui_language");
  int const   language = lang == "zh-CN" ? 1 : lang == "ja" ? 2 : 0;
  auto const  choice   = prompt(owner, release, language);
  if (!apply_choice(options, release.tag, choice, save)) {
    show_error_dialog(owner, language, true);
    return false;
  }
  if (choice.action != Choice::fetch) return false;
  if (!release.has_target()) {
    prompt_manual(owner, release, language);
    return false;
  }
  return run_update(owner, state_->root, state_->target, release, language, choice.keep, hooks);
}
}  // namespace engine::update
