export module dnc.engine.platform.process;
import std;
import dnc.engine.core.callback;

export namespace engine::platform::process {
[[nodiscard]] auto game_executable(std::string const& directory) -> std::string;
[[nodiscard]] auto launch() -> bool;
[[noreturn]] auto  invalid_arguments() noexcept -> void;
auto               emit_bytes(std::string_view text) -> bool;
auto               emit_line(std::string_view text) -> bool;
auto               emit_error(std::string_view text) -> bool;

struct Removal {
  unsigned           files{}, failures{};
  unsigned long long bytes{};
};

struct ProcessResult {
  std::string   text;
  unsigned long code{};
};

enum class ProcessError : std::uint8_t { launch, pipe, wait, cancelled };

struct RunCallbacks {
  static auto discard(std::string_view) noexcept -> void {}

  engine::FunctionRef<void(std::string_view)> on_line = discard;
  std::stop_token                             stop{};
};

auto module_directory() -> std::string;
auto with_cache_root(std::string const& path, engine::FunctionRef<void()> clear, Removal& result) -> void;
auto remove_files(std::string const& path, engine::FunctionRef<bool(std::string_view)> matches, Removal& result)
  -> void;
[[nodiscard]] auto
run(std::string const& dir, std::string const& exe, std::string const& args, RunCallbacks const& callbacks = {})
  -> std::expected<ProcessResult, ProcessError>;
}  // namespace engine::platform::process
