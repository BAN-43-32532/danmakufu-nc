export module dnc.engine.platform.process;
import std;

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

struct RunCallbacks {
  std::optional<std::function_ref<void(std::string_view)>> on_line{};
  std::stop_token                           stop{};
};

auto module_directory() -> std::string;
auto with_cache_root(std::string const& path, std::function_ref<void()> clear, Removal& result) -> void;
auto remove_files(std::string const& path, std::function_ref<bool(std::string_view)> matches, Removal& result)
  -> void;
auto run(std::string const& dir, std::string const& exe, std::string args) -> std::optional<ProcessResult>;
auto run(std::string const& dir, std::string const& exe, std::string args, RunCallbacks callbacks)
  -> std::optional<ProcessResult>;
}  // namespace engine::platform::process
