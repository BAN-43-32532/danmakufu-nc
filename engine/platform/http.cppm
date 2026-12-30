export module dnc.engine.platform.http;
import std;
import dnc.engine.core.callback;

export namespace engine::http {
struct Request {
  std::string_view address;
  std::string_view range;
  std::uint64_t    limit{};
  bool             head{}, follow{}, binary{};
};

struct Response {
  long          code{};
  std::string   location, final_url;
  std::uint64_t content_length{};
};
enum class Error { setup, transport, cancelled };
[[nodiscard]] auto fetch(Request request, std::stop_token stop, FunctionRef<bool(std::span<char>)> consume)
  -> std::expected<Response, Error>;
}  // namespace engine::http
