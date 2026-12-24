export module dnc.config.platform;
import std;

export namespace desktop {
[[nodiscard]] auto launch() -> bool;
[[noreturn]] void  invalid_arguments() noexcept;
bool               emit_bytes(std::string_view text);
bool               emit_line(std::string_view text);
bool               emit_error(std::string_view text);

struct Removal {
  unsigned           files{}, failures{};
  unsigned long long bytes{};
};

struct ProcessResult {
  std::string   text;
  unsigned long code{};
};

auto set_icons(void* handle) noexcept -> void;
auto module_directory() -> std::wstring;
auto with_cache_root(std::wstring const& path, std::function_ref<void()> clear, Removal& result) -> void;
auto remove_files(std::wstring const& path, std::function_ref<bool(std::wstring_view)> matches, Removal& result)
  -> void;
auto run(std::wstring const& dir, std::wstring const& exe, std::wstring args) -> std::optional<ProcessResult>;
}  // namespace desktop
