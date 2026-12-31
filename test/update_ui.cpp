#include <version>
#include <winsock2.h>
#include <windows.h>
#include <bcrypt.h>
import std;
import dnc.engine.platform;
import dnc.engine.platform.update;

namespace chrono = std::chrono;
namespace fs = std::filesystem;
namespace ranges = std::ranges;

namespace {
using namespace engine::update;

struct Settings {
  int language{};
  std::string_view dialog{"flow"};
  bool primary{true}, secondary{true}, keep{true}, manual{}, headless{};
  unsigned size{8}, rate{2048}, fail{101};

  bool parse(std::string_view arg) {
    if (arg == "--keep-off") keep = false;
    else if (arg == "--no-target") manual = true;
    else if (arg == "--headless") headless = true;
    else {
      auto pos = arg.find('=');
      if (pos == arg.npos) return false;
      auto key = arg.substr(0, pos), value = arg.substr(pos + 1);
      if (key == "--lang") {
        language = value == "en" ? 0 : value == "zh-CN" ? 1 : value == "ja" ? 2 : -1;
        return language >= 0;
      }
      if (key == "--dialog") {
        dialog = value;
        return value == "flow" || value == "progress" || value == "prompt" || value == "manual" || value == "error";
      }
      if (key == "--primary" || key == "--secondary") {
        (key == "--primary" ? primary : secondary) = value == "up";
        return value == "up" || value == "down";
      }
      unsigned n{};
      auto end = value.data() + value.size();
      auto [last, error] = std::from_chars(value.data(), end, n);
      if (last != end || error != std::errc{}) return false;
      if (key == "--size-mb" && n && n <= 512) size = n;
      else if (key == "--rate-kbps" && n) rate = n;
      else if (key == "--fail-at" && n <= 100) fail = n;
      else return false;
    }
    return true;
  }
};

auto hex(std::span<UCHAR const> data) -> std::string {
  std::string out;
  for (auto b: data) out += std::format("{:02x}", b);
  return out;
}

auto digest(std::string& body) {
  std::array<UCHAR, 32> hash{};
  if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(body.data()),
                 static_cast<ULONG>(body.size()), hash.data(), 32))
    std::terminate();
  return hash;
}

struct Socket {
  SOCKET fd{INVALID_SOCKET};
  ~Socket() { if (fd != INVALID_SOCKET) closesocket(fd); }
  bool write(std::string_view data) const {
    while (!data.empty()) {
      auto n = send(fd, data.data(), static_cast<int>(data.size()), 0);
      if (n <= 0) return false;
      data.remove_prefix(static_cast<std::size_t>(n));
    }
    return true;
  }
};

struct Fixture {
  Settings options;
  Socket listener;
  std::string endpoints, key, manifest, signature, asset;
  std::jthread worker;

  bool start() {
    asset.assign(static_cast<std::size_t>(options.size) << 19, 'x');
    auto hash = hex(digest(asset));
    manifest = R"({"version":"9.9.9","notes_en":"Local update test","notes_zh":"本地更新测试","notes_ja":"更新テスト")";
    if (!options.manual)
      for (auto id: {"dnc", "config"})
        manifest += std::format(R"(,"{0}_file":"{1}","{0}_sha256":"{2}","{0}_size":{3})",
                                id, std::string_view{id} == "dnc" ? "dnc.exe" : "dnc_config.exe", hash, asset.size());
    manifest += "}";
    BCRYPT_KEY_HANDLE signing{};
    if (BCryptGenerateKeyPair(BCRYPT_ECDSA_P256_ALG_HANDLE, &signing, 256, 0)) return false;
    std::unique_ptr<void, decltype(&BCryptDestroyKey)> guard{signing, BCryptDestroyKey};
    std::array<UCHAR, sizeof(BCRYPT_ECCKEY_BLOB) + 64> blob{};
    ULONG n{};
    if (BCryptFinalizeKeyPair(signing, 0) ||
        BCryptExportKey(signing, nullptr, BCRYPT_ECCPUBLIC_BLOB, blob.data(), ULONG(blob.size()), &n, 0)) return false;
    key = hex(std::span{blob}.last<64>());
    auto sha = digest(manifest);
    signature.resize(64);
    if (BCryptSignHash(signing, nullptr, sha.data(), 32, reinterpret_cast<PUCHAR>(signature.data()), 64, &n, 0))
      return false;
    listener.fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int len = sizeof(address);
    auto ptr = reinterpret_cast<sockaddr*>(&address);
    if (bind(listener.fd, ptr, len) || listen(listener.fd, 8) || getsockname(listener.fd, ptr, &len)) return false;
    auto base = std::format("http://127.0.0.1:{}/", ntohs(address.sin_port));
    endpoints = base + "lenen.vip/manifest.json;" + base + "github/manifest.json";
    worker = std::jthread{[this](std::stop_token stop) {
      while (!stop.stop_requested()) {
        WSAPOLLFD poll{listener.fd, POLLRDNORM, 0};
        if (WSAPoll(&poll, 1, 50) <= 0) continue;
        Socket client{accept(listener.fd, nullptr, nullptr)};
        if (client.fd == INVALID_SOCKET) continue;
        DWORD timeout{1000};
        for (auto opt: {SO_RCVTIMEO, SO_SNDTIMEO})
          setsockopt(client.fd, SOL_SOCKET, opt, reinterpret_cast<char*>(&timeout), sizeof(timeout));
        serve(client, stop);
      }
    }};
    return true;
  }

  void serve(Socket const& client, std::stop_token stop) const {
    std::string request;
    std::string chunk(1024, '\0');
    while (!request.contains("\r\n") && request.size() < 4096) {
      auto n = recv(client.fd, chunk.data(), static_cast<int>(chunk.size()), 0);
      if (n <= 0) return;
      request.append(chunk.data(), static_cast<std::size_t>(n));
    }
    auto path = std::string_view{request}.substr(0, request.find("\r\n"));
    bool up = path.starts_with("GET /lenen.vip/") ? options.primary : options.secondary;
    if (!up) {
      client.write("HTTP/1.1 503 Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
      return;
    }
    bool binary = path.contains(".exe ");
    std::string_view data = binary ? asset : path.contains(".sig ") ? signature : manifest;
    if (!client.write(std::format("HTTP/1.1 200 OK\r\nContent-Length: {}\r\nConnection: close\r\n\r\n", data.size()))) return;
    if (!binary) {
      client.write(data);
      return;
    }
    auto offset = path.contains("dnc_config.exe") ? asset.size() : 0uz;
    auto limit = 2 * asset.size() * options.fail / 100;
    auto start = chrono::steady_clock::now();
    std::size_t sent{};
    auto        rate = static_cast<std::size_t>(options.rate) * 1024;
    while (!data.empty() && !stop.stop_requested()) {
      if (offset + sent >= limit) return;
      auto count = ranges::min({data.size(), 16384uz, rate / 20, limit - offset - sent});
      if (!client.write(data.substr(0, count))) return;
      sent += count;
      data.remove_prefix(count);
      if (!data.empty()) std::this_thread::sleep_until(start + chrono::milliseconds{sent * 1000 / rate});
    }
  }
};

auto run(Settings options) -> int {
  Fixture server{};
  server.options = options;
  if (!server.start()) return 1;
  auto release = probe(server.endpoints, server.key);
  int lang = options.language;
  if (!release || options.dialog == "error") {
    if (options.headless) std::println("local manifest probe failed");
    if (!options.headless) show_error_dialog(nullptr, lang);
    return release ? 0 : 1;
  }
  if (!options.headless && (options.dialog == "prompt" || options.dialog == "flow")) {
    auto choice = prompt(nullptr, *release, lang, options.keep);
    if (options.dialog == "prompt" || choice.action != Choice::fetch) return 0;
  }
  if (options.dialog == "manual" || !release->has_target()) {
    if (!options.headless) prompt_manual(nullptr, *release, lang);
    return 0;
  }
  std::error_code ec;
  auto parent = fs::temp_directory_path(ec);
  if (ec) {
    if (options.headless) std::println("temporary directory lookup failed: {}", ec.message());
    return 1;
  }
  auto folder = parent / std::format("dnc-update-{}-{}", GetCurrentProcessId(), GetTickCount64());
  if (!fs::create_directory(folder, ec)) {
    if (options.headless) std::println("temporary directory creation failed: {}", ec.message());
    return 1;
  }
  auto runner = [&](Progress& progress) {
    return download(folder, *release, progress) && options.fail != 100;
  };
  Progress progress{};
  bool ok = options.headless ? runner(progress) : show_download_dialog(nullptr, *release, lang, runner);
  fs::remove_all(folder, ec);
  if (options.headless) std::println("local manifest targets={} download={} cleanup={}", release->has_target(), ok, !ec);
  return ok && !ec ? 0 : 1;
}
}  // namespace

int main(int argc, char** argv) {
  auto arguments = engine::platform::normalize_arguments(argc, argv);
  Settings options{};
  for (std::size_t index = 1; index < arguments.size(); ++index)
    if (!options.parse(arguments[index])) return 2;
  WSADATA data{};
  if (WSAStartup(MAKEWORD(2, 2), &data)) return 1;
  auto code = run(options);
  WSACleanup();
  return code;
}
