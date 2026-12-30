module dnc.engine.platform.console;
import std;

namespace engine::platform::console {
auto emit(std::string_view text, bool failure) -> bool {
  auto& out = failure ? std::cerr : std::cout;
  out << text;
  return static_cast<bool>(out.flush());
}

[[noreturn]] auto invalid_arguments() noexcept -> void { std::quick_exit(2); }
}  // namespace engine::platform::console
