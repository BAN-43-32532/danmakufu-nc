module dnc.config.cache;
import std;
import dnc.vendor.sdl;
import dnc.config.platform;
import dnc.engine.core.diag;
import dnc.engine.core.types;

namespace {
bool recognized(std::wstring_view name, bool shader) {
  if (!shader && name == engine::io::native_key) return true;
  auto const dot = name.rfind(L'.');
  if (dot == name.npos || !dot) return false;
  auto const suffix = name.substr(dot);
  name              = name.substr(0, dot);
  if (!shader) {
    return (suffix == L".seq" || suffix == L".src" || suffix == L".ir" || suffix == L".sse2" || suffix == L".avx2")
        && name.find_first_not_of(L"0123456789") == name.npos;
  }
  if (suffix != L".bin") return false;
  if (name.starts_with(L"dxbc-")) name.remove_prefix(5);
  else if (name.starts_with(L"spv-")) name.remove_prefix(4);
  else return false;
  return name.size() == 16 && name.find_first_not_of(L"0123456789abcdef") == name.npos;
}
}  // namespace

static CacheResult cache_action(bool compile, int page, ui::Report report) {
  auto const error = CacheResult::message(report == ui::Report::cli ? ui::cli_cache_error : ui::cache_error);
  auto const dir   = desktop::module_directory();
  if (dir.empty()) return error;
  if (!compile) {
    desktop::Removal removed;
    auto             clear = [&](std::wstring const& path, bool shader) {
      desktop::remove_files(path, [&](std::wstring_view name) { return recognized(name, shader); }, removed);
    };
    desktop::with_cache_root(dir + L"dnc_cache", [&] {
      clear(dir + engine::io::script_cache, false);
      clear(dir + engine::io::shader_cache, true);
    }, removed);
    clear(dir + L"dnc_script_cache", false);
    clear(dir + L"dnc_shader_cache", true);
    return CacheResult::cleared(removed.files, removed.bytes, removed.failures, report);
  }
  auto         exe   = dir + L"dnc.exe";
  std::wstring args  = L"\"" + exe + L"\" --precompile . --simd=auto";
  args              += std::array{L" --codepage=auto", L" --codepage=cp932", L" --codepage=cp936"}[page];
  auto const process = desktop::run(dir, exe, std::move(args));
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
    if (report == ui::Report::cli && !desktop::emit_error(format_diagnostic_line(*first) + "\n")) return error;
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
