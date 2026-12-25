module dnc.config.cache;
import std;
import dnc.engine.core.directory;
import dnc.vendor.sdl;
import dnc.engine.platform.process;
import dnc.engine.core.diag;
import dnc.engine.core.type;

namespace {
bool recognized(std::string_view name, bool shader) {
  if (!shader && name == engine::io::utf8_path(engine::io::native_key)) return true;
  auto const dot = name.rfind('.');
  if (dot == name.npos || !dot) return false;
  auto const suffix = name.substr(dot);
  name              = name.substr(0, dot);
  if (!shader) {
    return (suffix == ".seq" || suffix == ".src" || suffix == ".ir" || suffix == ".sse2" || suffix == ".avx2")
        && name.find_first_not_of("0123456789") == name.npos;
  }
  if (suffix != ".bin") return false;
  if (name.starts_with("dxbc-")) name.remove_prefix(5);
  else if (name.starts_with("spv-")) name.remove_prefix(4);
  else return false;
  return name.size() == 16 && name.find_first_not_of("0123456789abcdef") == name.npos;
}
}  // namespace

static CacheResult cache_action(bool compile, int page, ui::Report report) {
  auto const error = CacheResult::message(report == ui::Report::cli ? ui::cli_cache_error : ui::cache_error);
  auto const dir   = engine::platform::process::module_directory();
  if (dir.empty()) return error;
  if (!compile) {
    engine::platform::process::Removal removed;
    auto             clear = [&](std::string const& path, bool shader) {
      engine::platform::process::remove_files(path, [&](std::string_view name) { return recognized(name, shader); }, removed);
    };
    engine::platform::process::with_cache_root(dir + "dnc_cache", [&] {
      clear(dir + engine::io::utf8_path(engine::io::script_cache), false);
      clear(dir + engine::io::utf8_path(engine::io::shader_cache), true);
    }, removed);
    clear(dir + "dnc_script_cache", false);
    clear(dir + "dnc_shader_cache", true);
    return CacheResult::cleared(removed.files, removed.bytes, removed.failures, report);
  }
  auto         exe   = dir + "dnc.exe";
  std::string args  = "\"" + exe + "\" --precompile . --simd=auto";
  args              += std::array{" --codepage=auto", " --codepage=cp932", " --codepage=cp936"}[page];
  auto const process = engine::platform::process::run(dir, exe, std::move(args));
  if (!process) return error;
  using namespace engine::diag;
  std::optional<PrecompileSummary> summary;
  std::optional<Diagnostic>        first;
  for (auto part: std::views::split(process->text, '\n')) {
    auto const line = std::string_view(part);
    if (auto parsed = parse_summary_line(line)) summary = *parsed;
    else if (!first) {
      auto item = parse_diagnostic_line(line);
      if (item && item->severity == Severity::error) first = std::move(item);
    }
  }
  if (!summary) return error;
  auto const& s       = *summary;
  bool const  success = !process->code && !s.errors && !first && (s.scripts || s.shaders);
  std::string detail;
  if (first) {
    if (report == ui::Report::cli && !engine::platform::process::emit_error(format_diagnostic_line(*first) + "\n")) return error;
    auto name = first->path.substr(first->path.find_last_of("\\/") + 1);
    detail    = name + " (" + first->message + ")";
  }
  return CacheResult::compiled(success, s, detail, report);
}

struct CacheJob::State {
  struct Join {
    void operator()(SDL_Thread* thread) const noexcept { SDL_WaitThread(thread, nullptr); }
  };

  bool                              compile;
  int                               page;
  ui::Report                        report;
  CacheResult                       result{};
  std::unique_ptr<SDL_Thread, Join> worker{};

  static int run(void* context) {
    auto& job  = *static_cast<State*>(context);
    job.result = cache_action(job.compile, job.page, job.report);
    return 0;
  }
};

CacheJob::CacheJob()  = default;
CacheJob::~CacheJob() = default;

bool CacheJob::start(bool compile, int page, ui::Report report) {
  if (busy() || page < 0 || page >= std::ssize(ui::encodings)) return false;
  auto job = std::make_unique<State>(compile, page, report);
  job->worker.reset(sdl::create_thread(State::run, "dnc cache", job.get()));
  if (!job->worker) return false;
  state_ = std::move(job);
  return true;
}

bool CacheJob::poll(CacheResult& out) {
  if (!state_ || SDL_GetThreadState(state_->worker.get()) != SDL_THREAD_COMPLETE) return false;
  state_->worker.reset();
  out = std::move(state_->result);
  state_.reset();
  return true;
}
