module;
#ifdef _WIN32
#  include <version>
#  include <windows.h>

// Certificate declarations use Win32 types.
#  include <wincrypt.h>
#endif
module dnc.engine.platform.http;
import std;
import dnc.vendor.curl;
import dnc.engine.core.callback;

namespace engine::http {
namespace {
namespace chrono                = std::chrono;
// Match the existing connect, manifest and full archive budgets.
constexpr auto connect_timeout  = chrono::seconds{2};
constexpr auto probe_timeout    = chrono::seconds{6};
constexpr auto download_timeout = chrono::minutes{15};
// Initial release URL plus at most three CDN redirects.
constexpr auto max_redirects    = 3L;
constexpr auto first_success    = 200L;
constexpr auto partial          = 206L;

#ifdef _WIN32
// Mbed TLS consumes a PEM bundle. Read the Windows ROOT store for each HTTPS session.
auto roots() -> std::string {
  auto store = CertOpenSystemStoreW(0, L"ROOT");
  if (!store) return {};
  std::string    pem;
  PCCERT_CONTEXT cert{};
  while ((cert = CertEnumCertificatesInStore(store, cert))) {
    DWORD size{};
    if (
      !CryptBinaryToStringA(cert->pbCertEncoded, cert->cbCertEncoded, CRYPT_STRING_BASE64HEADER, nullptr, &size)
      || !size
    )
      continue;
    auto const offset = pem.size();
    pem.resize(offset + size);
    if (!CryptBinaryToStringA(
          cert->pbCertEncoded, cert->cbCertEncoded, CRYPT_STRING_BASE64HEADER, pem.data() + offset, &size
        ))
      size = 0;
    pem.resize(offset + size);
  }
  CertCloseStore(store, 0);
  return pem;
}
#endif
struct Transfer {
  CURL*                              handle;
  std::stop_token                    stop;
  FunctionRef<bool(std::span<char>)> consume;
  std::uint64_t                      remaining;
  bool                               ranged;

  static auto write(char* bytes, std::size_t size, std::size_t count, void* context) noexcept -> std::size_t {
    auto& self = *static_cast<Transfer*>(context);
    long  code{};
    if (self.stop.stop_requested() || curl_easy_getinfo(self.handle, CURLINFO_RESPONSE_CODE, &code) != CURLE_OK)
      return 0;
    auto const n = count * size;
    if (code != first_success && !(self.ranged && code == partial)) return 0;
    if (n > self.remaining || !self.consume({bytes, n})) return 0;
    self.remaining -= n;
    return n;
  }

  static auto progress(void* context, curl_off_t, curl_off_t, curl_off_t, curl_off_t) noexcept -> int {
    return static_cast<Transfer*>(context)->stop.stop_requested() ? 1 : 0;
  }
};

struct Runtime {
  bool ready = curl_global_init(curl_global_default) == CURLE_OK;

  ~Runtime() {
    if (ready) curl_global_cleanup();
  }
};

struct Active {
  CURLM* multi;
  CURL*  easy;

  ~Active() { curl_multi_remove_handle(multi, easy); }
};
}  // namespace

auto fetch(Request request, std::stop_token stop, FunctionRef<bool(std::span<char>)> consume)
  -> std::expected<Response, Error> {
  if (stop.stop_requested()) return std::unexpected(Error::cancelled);
  // C++ initializes this immutable guard once, before either racing request can
  // create a handle. Keep Winsock and TLS alive until all request owners exit.
  static Runtime const runtime{};
  if (!runtime.ready) return std::unexpected(Error::setup);
  // Cleanup may still invoke callbacks. Their state must outlive the easy handle.
  Transfer transfer{nullptr, stop, consume, request.limit, !request.range.empty()};
  std::unique_ptr<CURL, decltype(&curl_easy_cleanup)>   easy{curl_easy_init(), curl_easy_cleanup};
  std::unique_ptr<CURLM, decltype(&curl_multi_cleanup)> multi{curl_multi_init(), curl_multi_cleanup};
  if (!easy || !multi) return std::unexpected(Error::setup);
  auto*      handle = easy.get();
  auto const option = [handle](CURLoption key, auto value) { return curl_easy_setopt(handle, key, value) == CURLE_OK; };
  auto const address = std::string{request.address};
  auto const range   = std::string{request.range};
  auto const secure  = address.starts_with("https://");
  if (!secure && !address.starts_with("http://127.0.0.1:")) return std::unexpected(Error::setup);
  transfer.handle    = handle;
  auto const timeout = request.binary ? download_timeout : probe_timeout;
  if (
    !option(CURLOPT_URL, address.c_str())
    || !option(CURLOPT_USERAGENT, "dnc")
    || !option(CURLOPT_PROTOCOLS_STR, secure ? "https" : "http")
    || !option(CURLOPT_REDIR_PROTOCOLS_STR, "https")
    || !option(CURLOPT_FOLLOWLOCATION, request.follow ? 1L : 0L)
    || !option(CURLOPT_MAXREDIRS, max_redirects)
    || !option(CURLOPT_NOSIGNAL, 1L)
    || !option(CURLOPT_NOPROXY, "127.0.0.1")
    || !option(CURLOPT_SSL_VERIFYPEER, 1L)
    || !option(CURLOPT_SSL_VERIFYHOST, 2L)
    || !option(CURLOPT_SSLVERSION, static_cast<long>(curl_tls_12))
    || !option(CURLOPT_CONNECTTIMEOUT, static_cast<long>(connect_timeout.count()))
    || !option(CURLOPT_TIMEOUT, static_cast<long>(timeout.count()))
    || !option(CURLOPT_NOBODY, request.head ? 1L : 0L)
    || (!request.head && !option(CURLOPT_MAXFILESIZE_LARGE, static_cast<curl_off_t>(request.limit)))
    || (!range.empty() && !option(CURLOPT_RANGE, range.c_str()))
    || !option(CURLOPT_WRITEFUNCTION, &Transfer::write)
    || !option(CURLOPT_WRITEDATA, &transfer)
    || !option(CURLOPT_NOPROGRESS, 0L)
    || !option(CURLOPT_XFERINFOFUNCTION, &Transfer::progress)
    || !option(CURLOPT_XFERINFODATA, &transfer)
  )
    return std::unexpected(Error::setup);
#ifdef _WIN32
  if (secure) {
    auto      pem = roots();
    curl_blob bundle{pem.data(), pem.size(), curl_blob_copy};
    if (pem.empty() || !option(CURLOPT_CAINFO_BLOB, &bundle)) return std::unexpected(Error::setup);
  }
#endif
  if (curl_multi_add_handle(multi.get(), handle) != CURLM_OK) return std::unexpected(Error::setup);
  Active             active{multi.get(), handle};
  std::stop_callback wake{stop, [&] { curl_multi_wakeup(multi.get()); }};
  int                running{};
  do {
    if (stop.stop_requested()) return std::unexpected(Error::cancelled);
    if (curl_multi_perform(multi.get(), &running) != CURLM_OK) return std::unexpected(Error::transport);
    if (
      running
      && curl_multi_poll(multi.get(), nullptr, 0, static_cast<int>(chrono::milliseconds{timeout}.count()), nullptr)
           != CURLM_OK
    )
      return std::unexpected(Error::transport);
  } while (running);
  int         queued{};
  auto const* message = curl_multi_info_read(multi.get(), &queued);
  if (stop.stop_requested()) return std::unexpected(Error::cancelled);
  if (!message || message->msg != CURLMSG_DONE || message->data.result != CURLE_OK)
    return std::unexpected(Error::transport);
  Response   result;
  char*      final_url{};
  char*      redirect{};
  curl_off_t length{};
  if (
    curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &result.code) != CURLE_OK
    || curl_easy_getinfo(handle, CURLINFO_EFFECTIVE_URL, &final_url) != CURLE_OK
    || curl_easy_getinfo(handle, CURLINFO_REDIRECT_URL, &redirect) != CURLE_OK
    || curl_easy_getinfo(handle, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &length) != CURLE_OK
  )
    return std::unexpected(Error::transport);
  if (!request.head && result.code != first_success && !(transfer.ranged && result.code == partial))
    return std::unexpected(Error::transport);
  if (final_url) result.final_url = final_url;
  if (redirect) result.location = redirect;
  if (length > 0) result.content_length = static_cast<std::uint64_t>(length);
  return result;
}
}  // namespace engine::http
