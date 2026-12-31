module dnc.engine.platform.process;
import std;
import dnc.vendor.sdl;
import dnc.engine.core.callback;
import dnc.engine.core.vfs;
import dnc.engine.platform.console;

namespace views = std::views;

namespace engine::platform::process {
namespace fs = std::filesystem;

auto game_executable(std::string const& directory) -> std::string { return (fs::path{directory} / "dnc").string(); }

auto module_directory() -> std::string { return fs::path{vfs::module_path()}.parent_path().string() + "/"; }

auto emit_bytes(std::string_view text) -> bool { return console::emit(text); }

auto emit_line(std::string_view text) -> bool { return console::emit(text); }

auto emit_error(std::string_view text) -> bool { return console::emit(text, true); }

[[noreturn]] auto invalid_arguments() noexcept -> void { console::invalid_arguments(); }

auto launch() -> bool {
  auto                             path = game_executable(module_directory());
  std::array<char const*, 2> const command{path.c_str(), nullptr};
  auto*                            child = SDL_CreateProcess(command.data(), false);
  if (!child) return false;
  SDL_DestroyProcess(child);
  return true;
}

namespace {
auto directory(std::string const& path, Removal& result) -> bool {
  std::error_code ec;
  auto            info = fs::symlink_status(path, ec);
  if (fs::is_directory(info) && !ec) return true;
  if (ec != std::errc::no_such_file_or_directory) ++result.failures;
  return false;
}

auto prune(std::string const& path, Removal& result) -> void {
  std::error_code ec;
  fs::remove(path, ec);
  if (ec && ec != std::errc::directory_not_empty) ++result.failures;
}
}  // namespace

auto with_cache_root(std::string const& path, FunctionRef<void()> clear, Removal& result) -> void {
  if (directory(path, result)) {
    clear();
    prune(path, result);
  }
}

auto remove_files(std::string const& path, FunctionRef<bool(std::string_view)> matches, Removal& result) -> void {
  if (!directory(path, result)) return;
  std::error_code ec;
  for (fs::directory_iterator it{path, ec}; !ec && it != fs::directory_iterator{}; it.increment(ec)) {
    auto const& p = it->path();
    if (!matches(p.filename().string()) || !fs::is_regular_file(it->symlink_status(ec))) continue;
    auto bytes = it->file_size(ec);
    if (ec) break;
    if (fs::remove(p, ec)) {
      ++result.files;
      result.bytes += bytes;
    }
    if (ec) break;
  }
  if (ec) ++result.failures;
  else prune(path, result);
}

auto run(std::string const& dir, std::string const& exe, std::string const& args, RunCallbacks const& callbacks)
  -> std::expected<ProcessResult, ProcessError> {
  if (callbacks.stop.stop_requested()) return std::unexpected(ProcessError::cancelled);
  if (fs::path{exe}.parent_path().lexically_normal() != (fs::path{dir} / "dnc").parent_path().lexically_normal())
    return std::unexpected(ProcessError::launch);
  std::istringstream input{args};
  std::string        word;
  if (!(input >> std::quoted(word)) || word != exe) return std::unexpected(ProcessError::launch);
  std::vector<std::string> words{exe};
  while (input >> std::quoted(word)) words.push_back(word == "." ? dir : word);
  std::vector<char const*> argv;
  for (auto const& arg: words) argv.push_back(arg.c_str());
  argv.push_back(nullptr);
  std::unique_ptr<SDL_Process, decltype(&SDL_DestroyProcess)> child{
    SDL_CreateProcess(argv.data(), true), SDL_DestroyProcess
  };
  if (!child) return std::unexpected(ProcessError::launch);
  int                                        code{};
  std::size_t                                length{};
  std::unique_ptr<void, decltype(&SDL_free)> output{SDL_ReadProcess(child.get(), &length, &code), SDL_free};
  if (!output) return std::unexpected(ProcessError::pipe);
  ProcessResult result{
    std::string{static_cast<char const*>(output.get()), length},
    static_cast<unsigned long>(code)
  };
  for (auto line: result.text | views::split('\n')) {
    if (callbacks.stop.stop_requested()) return std::unexpected(ProcessError::cancelled);
    if (!line.empty()) callbacks.on_line(std::string_view{line});
  }
  return result;
}
}  // namespace engine::platform::process
