module dnc.config.cache;
import std;
import dnc.engine.core.directory;
import dnc.vendor.sdl;
import dnc.engine.platform.process;
import dnc.engine.core.diag;
import dnc.engine.core.config;
import dnc.engine.core.type;

namespace {
auto is_hex16(std::string_view text) -> bool {
  return text.size() == 16 && text.find_first_not_of("0123456789abcdef") == text.npos;
}

auto recognized(std::string_view name, bool shader) -> bool {
  if (!shader && name == engine::io::utf8_path(engine::io::native_key)) return true;
  auto const dot = name.rfind('.');
  if (dot == name.npos || !dot) return false;
  auto const suffix = name.substr(dot);
  name              = name.substr(0, dot);
  if (!shader) {
    if (suffix == ".asset") return is_hex16(name);
    if (suffix == ".hot") return name.starts_with("stage-") && is_hex16(name.substr(6));
    return (suffix == ".seq" || suffix == ".src" || suffix == ".ir" || suffix == ".sse2" || suffix == ".avx2")
        && name.find_first_not_of("0123456789") == name.npos;
  }
  if (suffix != ".bin") return false;
  if (name.starts_with("dxbc-")) name.remove_prefix(5);
  else if (name.starts_with("spv-")) name.remove_prefix(4);
  else if (name.starts_with("pso-")) name.remove_prefix(4);
  else if (name.starts_with("builtin-")) name.remove_prefix(8);
  else return false;
  return is_hex16(name);
}
}  // namespace

static auto cache_action(auto& job) -> CacheResult {
  auto const report = job.report;
  auto const error  = CacheResult::message(report == ui::Report::cli ? ui::cli_cache_error : ui::cache_error);
  auto const dir    = engine::platform::process::module_directory();
  if (dir.empty()) return error;
  if (!job.compile) {
    engine::platform::process::Removal removed;
    auto                               clear = [&](std::string const& path, bool shader) {
      engine::platform::process::remove_files(path, [&](std::string_view name) {
        return recognized(name, shader);
      }, removed);
    };
    engine::platform::process::with_cache_root(dir + "dnc_cache", [&] {
      clear(dir + engine::io::utf8_path(engine::io::script_cache), false);
      clear(dir + engine::io::utf8_path(engine::io::shader_cache), true);
    }, removed);
    clear(dir + "dnc_script_cache", false);
    clear(dir + "dnc_shader_cache", true);
    return CacheResult::cleared(removed.files, removed.bytes, removed.failures, report);
  }
  auto const exe  = engine::platform::process::game_executable(dir);
  auto const args = std::format("\"{}\" --precompile . --simd=auto --progress {}", exe, job.arguments);
  using namespace engine::diag;
  std::optional<PrecompileSummary> summary;
  std::optional<Diagnostic>        first;
  auto const process = engine::platform::process::run(dir, exe, args, {.on_line = [&](std::string_view line) {
    if (auto item = engine::diag::parse_progress_line(line)) {
      {
        std::scoped_lock guard{job.mutex};
        job.progress = std::move(*item);
      }
      if (job.wake) job.wake();
    } else if (auto parsed = parse_summary_line(line)) summary = *parsed;
    else if (!first) {
      auto diagnostic = parse_diagnostic_line(line);
      if (diagnostic && diagnostic->severity == Severity::error) first = std::move(diagnostic);
    }
  }, .stop = job.stop.get_token()});
  if (job.stop.stop_requested()) return CacheResult::message(ui::maintenance[7]);
  if (!process || !summary) return error;
  auto const& s       = *summary;
  bool const  success = !process->code && !s.errors && !first && (s.scripts || s.shaders);
  std::string detail;
  if (first) {
    if (report == ui::Report::cli && !engine::platform::process::emit_error(format_diagnostic_line(*first) + "\n"))
      return error;
    auto name = first->path.substr(first->path.find_last_of("\\/") + 1);
    detail    = name + " (" + first->message + ")";
  }
  return CacheResult::compiled(success, s, detail, report);
}

struct CacheJob::State {
  struct Join {
    auto operator()(SDL_Thread* thread) const noexcept -> void { SDL_WaitThread(thread, nullptr); }
  };

  bool                                            compile;
  std::string                                     arguments;
  ui::Report                                      report;
  CacheResult                                     result{};
  std::mutex                                      mutex{};
  std::optional<engine::diag::PrecompileProgress> progress{};
  std::stop_source                                stop{};
  Wake                                            wake{};
  std::unique_ptr<SDL_Thread, Join>               worker{};

  static auto run(void* context) -> int {
    auto& job  = *static_cast<State*>(context);
    job.result = cache_action(job);
    return 0;
  }
};

CacheJob::CacheJob() = default;

CacheJob::~CacheJob() { cancel(); }

auto CacheJob::start(bool compile, engine::config::Options const& options, ui::Report report, Wake wake) -> bool {
  if (busy()) return false;
  auto job     = std::make_unique<State>();
  job->compile = compile;
  job->report  = report;
  job->wake    = wake;
  if (compile) {
    for (auto const* key: {"script_codepage", "game_mode", "legacy_multiline_string_line_offset"}) {
      auto const it = options.find(key);
      if (it == options.end() || !engine::config::valid(key, it->second)) return false;
    }
    job->arguments = std::format(
      "--codepage={} --game-mode={} --legacy-multiline-string-line-offset={}",
      options.at("script_codepage"),
      options.at("game_mode"),
      options.at("legacy_multiline_string_line_offset")
    );
  }
  job->worker.reset(sdl::create_thread(State::run, "dnc cache", job.get()));
  if (!job->worker) return false;
  state_ = std::move(job);
  return true;
}

auto CacheJob::poll(CacheResult& out) -> bool {
  if (!state_ || SDL_GetThreadState(state_->worker.get()) != SDL_THREAD_COMPLETE) return false;
  state_->worker.reset();
  out = std::move(state_->result);
  state_.reset();
  return true;
}

auto CacheJob::progress() const -> std::optional<engine::diag::PrecompileProgress> {
  if (!state_) return {};
  std::scoped_lock guard{state_->mutex};
  return state_->progress;
}

auto CacheJob::cancel() noexcept -> void {
  if (state_) state_->stop.request_stop();
}
