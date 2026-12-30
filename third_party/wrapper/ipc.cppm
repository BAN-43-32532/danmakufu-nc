module;
#if defined(__GNUC__) && !defined(__clang__)
#  include <algorithm>
#  include <cstdint>
#  include <format>
#  include <memory>
#  include <span>
#  include <stop_token>
#  include <string>
#  include <thread>
#  include <utility>
#  include <vector>
#endif
#include <poll.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_video.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
export module dnc.vendor.ipc;
#if !defined(__GNUC__) || defined(__clang__)
import std;
#endif

export namespace ipc {
inline constexpr std::size_t max_batch = 128uz * 1024;

namespace detail {
struct Socket {
  int value{-1};

  Socket(int fd): value{fd} {}

  Socket(Socket const&)                    = delete;
  auto operator=(Socket const&) -> Socket& = delete;

  ~Socket() {
    if (value >= 0) ::close(value);
  }

  auto local() const -> bool {
    ucred     peer{};
    socklen_t size = sizeof(peer);
    return !::getsockopt(value, SOL_SOCKET, SO_PEERCRED, &peer, &size)
        && size == sizeof(peer)
        && peer.uid == ::geteuid();
  }

  auto wait(int timeout) const -> bool {
    pollfd item{value, POLLIN, 0};
    return ::poll(&item, 1, timeout) > 0 && (item.revents & POLLIN);
  }
};

auto endpoint(int fd, std::string const& key, bool server) -> bool {
  sockaddr_un addr{};
  addr.sun_family = AF_UNIX;
  auto const name = std::format("dnc.{}.{}", ::geteuid(), key);
  if (name.size() >= sizeof(addr.sun_path)) return false;
  std::ranges::copy(name, addr.sun_path + 1);
  auto const* ptr  = reinterpret_cast<sockaddr const*>(&addr);
  auto const  size = static_cast<socklen_t>(sizeof(addr.sun_family) + 1 + name.size());
  return server ? (!::bind(fd, ptr, size) && !::listen(fd, 4)) : !::connect(fd, ptr, size);
}
}  // namespace detail

auto send(std::string const& key, std::span<char> payload) -> bool {
  if (payload.size() > max_batch) return false;
  detail::Socket fd{::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0)};
  if (fd.value < 0 || !detail::endpoint(fd.value, key, false) || !fd.local()) return false;
  char byte{};
  auto data = payload.empty() ? std::span{&byte, 1} : payload;
  if (::send(fd.value, data.data(), data.size(), MSG_NOSIGNAL) != static_cast<ssize_t>(data.size())) return false;
  return fd.wait(3000) && ::recv(fd.value, &byte, 1, 0) == 1 && byte == 1;
}

class Listener {
  using Deliver = bool (*)(void*, std::vector<std::string>);

  struct Request {
    std::weak_ptr<void>      owner;
    Deliver                  deliver;
    std::uint32_t            window;
    detail::Socket           client;
    std::vector<std::string> paths;

    static auto dispatch(void* ptr) -> void {
      std::unique_ptr<Request> req{static_cast<Request*>(ptr)};
      auto                     holder = req->owner.lock();
      auto*                    target = holder ? SDL_GetWindowFromID(req->window) : nullptr;
      char const ok = target && (req->paths.empty() || req->deliver(holder.get(), std::move(req->paths))) ? 1 : 0;
      if (ok) SDL_RaiseWindow(target);
      ::send(req->client.value, &ok, 1, MSG_NOSIGNAL);
    }
  };

  detail::Socket fd_{::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0)};
  std::jthread   worker_;

 public:
  ~Listener() {
    if (worker_.joinable()) {
      worker_.request_stop();
      ::shutdown(fd_.value, SHUT_RDWR);
    }
  }

  auto start(std::string const& key, std::uint32_t window, std::weak_ptr<void> owner, Deliver deliver) -> bool {
    if (worker_.joinable()) return true;
    if (!window || fd_.value < 0 || !detail::endpoint(fd_.value, key, true)) return false;
    worker_ = std::jthread{[this, owner, window, deliver](std::stop_token stop) {
      while (!stop.stop_requested()) {
        int const client = ::accept4(fd_.value, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK);
        if (client < 0) {
          if (stop.stop_requested()) break;
          continue;
        }
        auto req = std::make_unique<Request>(owner, deliver, window, client, std::vector<std::string>{});
        if (!req->client.local() || !req->client.wait(250)) continue;
        std::string data(max_batch, '\0');
        auto const  count = ::recv(client, data.data(), data.size(), MSG_TRUNC);
        if (count <= 0 || static_cast<std::size_t>(count) > data.size()) continue;
        data.resize(static_cast<std::size_t>(count));
        if (data.back() != '\0') continue;
        if (data.size() > 1) {
          for (std::size_t i{}; i < data.size();) {
            auto const end = data.find('\0', i);
            if (end == i || req->paths.size() >= 4096) {
              req->paths.clear();
              break;
            }
            req->paths.emplace_back(data.substr(i, end - i));
            i = end + 1;
          }
          if (req->paths.empty()) continue;
        }
        auto* raw = req.release();
        if (!SDL_RunOnMainThread(Request::dispatch, raw, false)) delete raw;
      }
    }};
    return true;
  }
};
}  // namespace ipc
