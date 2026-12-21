#include <csetjmp>
#include "GcLibImpl.hpp"
import std;
#include "../../GcLib/gstd/Order.hpp"
#include "../Common/BackendSettings.hpp"
#include <SDL3/SDL.h>
#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL_main.h>
#include "../../GcLib/gstd/EngineServices.hpp"
#include "../../GcLib/gstd/BatchContext.hpp"
import dnc.engine.platform;
import dnc.engine.update;

extern "C" {
__declspec(dllexport) DWORD NvOptimusEnablement                  = 1;
__declspec(dllexport) DWORD AmdPowerXpressRequestHighPerformance = 1;
}

bool precompile(std::string_view input, bool both);

namespace {
using engine::session::Step;
struct Session {
  engine::update::Check updates;
  woo::Order order;
  woo::Profile profile;
  engine::session::EngineCore core;
  gstd::script_engine::Installation install{core.runtime};
  woo::BatchContext batch{core.config.plan,core.context.jobs};
  gstd::script_machine::RetiredFrames retired;
  gstd::EngineServices services{core.context.log,core.context.jobs,core.context.audio,core.context.files,
                                &core.content,&core.pacer,&core.input,&core.pads};
  std::unique_ptr<EApplication> app;
  bool in_slack{}, pending_fullscreen{}, pending_resize{};

  Session(engine::session::Config snapshot,bool profiling)
    :core(std::move(snapshot),{},profiling ? &profile.native_compiled : nullptr) {
    if(profiling) {
      if(std::getenv("DNH_PROFILE_NO_READAHEAD"))core.runtime.options.queue=nullptr;
      profile.start();
    }
    if(!core.config.headless)gstd::script_machine::retirement=&retired;
  }
  ~Session(){gstd::script_machine::retirement=nullptr;}
};

auto configure(DnhConfiguration& config) -> engine::platform::WindowConfig
{
	auto title = config.GetWindowTitle();
	if (title.empty()) title = std::wstring(L"東方弾幕風 ph3 ") + DNH_VERSION;
	auto const extent = engine::presentation::resolve_window_extent(
		{config.GetScreenWidth(), config.GetScreenHeight(), config.GetWindowSize()});
	return {StringUtility::ConvertWideToMulti(title, CP_UTF8), extent.width, extent.height,
		config.GetScreenMode() == DirectGraphics::SCREENMODE_FULLSCREEN};
}

auto initialize(void** state, int argc, char** argv) -> SDL_AppResult {
  gstd::DebugUtility::DumpMemoryLeaksOnExit();
  bool profile = false, sampling = false;
  int pulse=0;
  auto jit = engine::script::Jit::async;
  bool disk_cache=true;
  if(argc>1 && std::string_view(argv[1])=="--precompile"){
    auto const target=argc==4 ? std::string_view(argv[3]) : std::string_view{};
    if(argc!=3 && !(argc==4 && (target=="--simd=avx2" || target=="--simd=auto")))return SDL_APP_FAILURE;
    DnhConfiguration config;
    auto const ok=precompile(argv[2],target=="--simd=avx2" || (target=="--simd=auto" && engine::simd::capabilities().avx2));
    return ok?SDL_APP_SUCCESS:SDL_APP_FAILURE;
  }
  bool                               headless = false, warp = false, dump_layers = false;
  int warp_from{}, warp_scale{1}, stage_seed{};
  bool sample_only{},hold_shot{};
  std::map<int,int> captures, stage_captures;
  std::wstring                       dump;
  engine::simd::Plan plan;
  backend_settings::Options options;
  bool strict = false;
  if (auto env = std::getenv("DNH_BACKEND"); env && *env) {
    options["backend"] = env;
    strict             = true;
  }
  bool live_stage = false;
  std::vector<int> checkpoints;
  int                limit = 0, stage_limit = 0;
  std::map<int, int> keys;
  auto parse_pos_int = [](char const* text, long& out) {
    char* end = nullptr;
    out       = strtol(text, &end, 10);
    return *end == '\0' && out > 0 && out < INT_MAX;
  };
  for (int i = 1; i < argc; ++i) {
    std::string_view arg = argv[i];
    if (arg == "--headless") headless = true;
    else if(arg=="--no-script-cache") disk_cache=false;
    else if(arg=="--jit=off") jit=engine::script::Jit::off;
    else if(arg=="--jit=sync") jit=engine::script::Jit::sync;
    else if(arg=="--jit=async") jit=engine::script::Jit::async;
    else if(arg.starts_with("--jit=")) return SDL_APP_FAILURE;
    else if(arg=="--profile") profile=true;
    else if(arg=="--frame-samples") sampling=profile=true;
    else if (arg.starts_with("--simd=")) {
      if (!plan.select(arg.substr(7))) {
        std::fprintf(stderr, "Unsupported SIMD tier: %s\n", argv[i]+7);
        return SDL_APP_FAILURE;
      }
    }
    else if (arg == "--live-stage") live_stage = true;
    else if (arg == "--warp-render") warp = true;
    else if (arg == "--sample-only") sample_only = true;
    else if (arg == "--hold-shot") hold_shot = true;
    else if (arg == "--pulse-frame" || arg == "--stage-seed" || arg == "--capture-frame" || arg == "--capture-stage" || arg == "--warp-scale") {
      long n = 0;
      if (++i >= argc || !parse_pos_int(argv[i], n)) return SDL_APP_FAILURE;
      if (arg == "--pulse-frame") pulse=n;
      else if (arg == "--stage-seed") stage_seed = n;
      else if (arg == "--warp-scale") {
        if (n > 2) return SDL_APP_FAILURE;
        warp_scale = n;
      } else (arg == "--capture-frame" ? captures : stage_captures).emplace(n, n);
    }
    else if (arg == "--dump-layers") dump_layers = true;
    else if (arg == "--dump-frame") {
      if (++i >= argc) return SDL_APP_FAILURE;
      dump = std::filesystem::path(reinterpret_cast<char8_t const*>(argv[i])).wstring();
    } else if (arg.starts_with("--") && arg.contains('=')) {
      auto split = arg.find('=');
      auto key   = arg.substr(2, split - 2);
      auto val   = arg.substr(split + 1);
      if (key == "backend") strict = true;
      else if (backend_settings::is_flag(key)) {
        if (!engine::text::parse_bool_flag(val)) return SDL_APP_FAILURE;
      } else if ((key == "gpu" || key == "filter" || key == "sprite_filter" || key == "cas_sharpness" || key == "fxaa_strength") && !backend_settings::valid(key, val)) {
        return SDL_APP_FAILURE;
      }
      options[std::string(key)] = val;
    } else if (arg == "--frames" || arg == "--stage-frames" || arg == "--checkpoint" || arg == "--warp-from") {
      long n = 0;
      if (++i >= argc || !parse_pos_int(argv[i], n)) return SDL_APP_FAILURE;
      if(arg=="--checkpoint") { checkpoints.push_back(n);continue; }
      (arg == "--warp-from" ? warp_from : arg == "--frames" ? limit : stage_limit) = n;
    } else if (arg == "--keys") {
      if (++i >= argc) return SDL_APP_FAILURE;
      std::map<std::string, int> const ids{
        { "SHOT",  EDirectInput::KEY_SHOT},
        { "BOMB",  EDirectInput::KEY_BOMB},
        {   "UP",    EDirectInput::KEY_UP},
        { "DOWN",  EDirectInput::KEY_DOWN},
        { "LEFT",  EDirectInput::KEY_LEFT},
        {"RIGHT", EDirectInput::KEY_RIGHT},
        {   "OK",    EDirectInput::KEY_OK}
      };
      auto const bytes = engine::vfs::read_file_bytes(
        std::filesystem::path(reinterpret_cast<char8_t const*>(argv[i])).wstring());
      if (!bytes) return SDL_APP_FAILURE;
      auto const tokens = engine::text::parse_timed_tokens(
        {reinterpret_cast<char const*>(bytes->data()), bytes->size()});
      if (!tokens || tokens->empty()) return SDL_APP_FAILURE;
      for (auto const& [frame, key] : *tokens) {
        if (frame <= 0 || !ids.contains(key) || !keys.emplace(frame, ids.at(key)).second)
          return SDL_APP_FAILURE;
      }
    }
  }
  if ((!warp && !dump.empty()) || (!headless && (warp || (!sampling && (!keys.empty() || stage_limit))))) return SDL_APP_FAILURE;
  if ((sampling && keys.empty()) || (pulse && !sampling)) return SDL_APP_FAILURE;
  if (live_stage && ((!headless && !sampling) || !stage_limit)) return SDL_APP_FAILURE;
  if (!keys.empty() && !stage_limit) stage_limit = 2000;
  if ((warp_from || dump_layers) && (!warp || !stage_limit || warp_from > stage_limit || (dump_layers && dump.empty())))
    return SDL_APP_FAILURE;
  if ((sample_only || !captures.empty() || !stage_captures.empty()) && (!warp || dump.empty())) return SDL_APP_FAILURE;
  if (((hold_shot || stage_seed) && !live_stage) || (warp_scale != 1 && !warp) || (!stage_captures.empty() && !stage_limit)) return SDL_APP_FAILURE;
  if (!headless) (void)engine::jobs::apply_performance_qos();
  auto*          config = DnhConfiguration::CreateInstance();
  for (auto const& [key, setting] : config->graphics) options.try_emplace(key, setting);
  struct ReleaseConfig {
    bool transferred{};
    ~ReleaseConfig(){ if(!transferred)DnhConfiguration::DeleteInstance(); }
  } release_config;
  auto request     = engine::presentation::make_backend_request(options, {strict, warp});
  auto wc          = configure(*config);
  auto const flags = graphics_backends::window_flags(request.name);
  bool const known = flags.has_value();
  wc.flags         = flags.value_or(0);
  if (!known && strict) {
    std::fprintf(stderr, "Unknown backend: %s\n", request.name.c_str());
    return SDL_APP_FAILURE;
  }
  engine::session::Config snapshot{
    headless, sampling || engine::presentation::option_flag(options, "mute"), plan, jit
  };
  snapshot.window = wc;
  auto root       = PathProperty::GetModuleDirectory();
  if (disk_cache) snapshot.scripts = root + L"dnc_script_cache";
  if (auto const* dir = _wgetenv(L"DNH_SHADER_CACHE")) {
    if (std::wstring_view(dir) != L"off") snapshot.shaders = dir;
  } else if (!headless)
    snapshot.shaders = root + L"dnc_shader_cache";
  snapshot.backend = std::move(request);
  snapshot.sprite_filter = engine::presentation::make_sprite_filter(options);
  snapshot.present = engine::presentation::make_present_config(options);
  auto* session=new Session(std::move(snapshot),profile);
  *state=session;
  release_config.transferred=true;
  auto& core=session->core;
  auto opened=core.open_window(strict);
  if(!opened)return SDL_APP_FAILURE;
  bool const window_fallback=*opened;
  if(!claim(core,Step::window))return SDL_APP_FAILURE;
  auto* logger = ELogger::CreateInstance();
  if(!claim(core,Step::logger))return SDL_APP_FAILURE;
  logger->BindLog(session->services);
  logger->Initialize(headless || sampling || config->IsLogFile(), !headless && config->IsLogWindow());
  auto version=engine::log::fingerprint(DNC_ENGINE_VERSION,DNC_GIT_COMMIT,DNC_BUILD_CONFIG);
  if(!headless) core.overlay.attach(core.context.log,version,config->IsLogWindow(),!config->IsMouseVisible());
  engine::overlay::startup(core.context.log,version,{wc.fullscreen,config->GetScreenWidth(),config->GetScreenHeight(),
    wc.width,wc.height,config->GetFpsType(),config->IsLogWindow(),config->IsLogFile(),config->IsMouseVisible(),
    config->GetPadIndex(),config->GetPackageScriptPath(),root,core.config.mute,headless,warp,DnhConfiguration::codepageOverride},options);
  session->app=std::make_unique<EApplication>();
  auto* app=session->app.get();
  app->owner=&core;
  if(!claim(core,Step::application))return SDL_APP_FAILURE;
  auto effective = core.config.backend;
  if (window_fallback || !known) {
    std::fprintf(stderr,
        window_fallback ? "Configured backend %s window unavailable, falling back to auto\n"
                        : "Unknown configured backend: %s, falling back to auto\n",
        effective.name.c_str());
    Logger::WriteWarn(window_fallback ? L"Configured backend window unavailable, falling back to auto"
                                     : L"Unknown configured backend, falling back to auto");
    effective.name = "auto";
  }
  app->context = &session->services;
  app->backend_request     = std::move(effective);
  app->headless            = headless;
  app->sampling=sampling;
  app->pulse=pulse;
  app->warp                = warp;
  app->dump                = std::move(dump);
  app->warp_from           = warp_from;
  app->warp_scale          = warp_scale;
  app->sample_only         = sample_only;
  app->hold_shot           = hold_shot;
  app->stage_seed          = stage_seed;
  app->captures            = std::move(captures);
  app->stage_captures      = std::move(stage_captures);
  app->dump_layers         = dump_layers;
  app->sprite_filter = core.config.sprite_filter;
  app->present = core.config.present;
  app->live_stage = live_stage;
  app->checkpoints=std::move(checkpoints);
  app->stage_limit = stage_limit;
  app->frame_limit = limit ? limit : stage_limit ? 3000 : 300;
  app->keys        = std::move(keys);
  app->started     = timeGetTime();
  auto window      = static_cast<HWND>(session->core.window.native_handle());
  if (window) {
    if (!config->IsMouseVisible() && !core.overlay.visible()) SDL_HideCursor();
    session->core.metrics = session->core.window.metrics();
    auto const& info = session->core.metrics;
    Logger::WriteTop(std::format(L"SDL window={}x{} pixels={}x{} logical={}x{} refresh={:.3f} Hz ratio={:.3f}",
      info.width,info.height,info.pixel_width,info.pixel_height,config->GetScreenWidth(),config->GetScreenHeight(),info.rate.hz,info.rate.ticks_ratio));
  }
  if (window) app->initial_dpi = session->core.metrics.display_scale;
  if (!app->Start(window)) {
    gstd::RuntimeFailure::report(L"Application initialization failed");
    return SDL_APP_FAILURE;
  }
  if (window && !session->core.window.show()) {
    gstd::RuntimeFailure::report(L"Cannot show the game window");
    return SDL_APP_FAILURE;
  }
  if (window) session->updates.begin({argv, static_cast<std::size_t>(argc)}, config->graphics, [config] { return config->SaveConfigFile(true); });
  return SDL_APP_CONTINUE;
}

auto report_failure(std::string_view message) -> SDL_AppResult {
  std::fprintf(stderr, "executor: %.*s\n", static_cast<int>(message.size()), message.data());
  auto const wide = engine::text::from_utf8(message).value_or(L"Executor failure");
  Logger::WriteError(wide);
  auto const log = PathProperty::GetModuleDirectory() + PathProperty::GetModuleName() + L".log";
  auto const path = GetFileAttributesW(log.c_str()) == INVALID_FILE_ATTRIBUTES ? std::string{} : engine::text::to_utf8(log).value_or("");
  engine::platform::show_error_dialog({
    .heading = "The game stopped unexpectedly", .summary = message, .log_path = path, .headless = ErrorDialog::headless
  });
  return SDL_APP_FAILURE;
}

template<class action>
auto guarded(action fn) -> SDL_AppResult {
  auto result = fn();
  auto message = gstd::RuntimeFailure::take();
  if (!message.empty()) return report_failure(engine::text::to_utf8(message).value_or("Executor failure"));
  return result;
}
}  // namespace

SDL_AppResult SDLCALL SDL_AppInit(void** state, int argc, char** argv) {
  std::vector<char*> args{argv[0]};
  DnhConfiguration::codepageOverride = {};
  for (int i = 1; i < argc; ++i) {
    std::string_view arg = argv[i];
    if (arg == "--codepage") return SDL_APP_FAILURE;
    if (!arg.starts_with("--codepage=")) args.push_back(argv[i]);
    else if (backend_settings::valid("script_codepage", arg.substr(11))) DnhConfiguration::codepageOverride = arg.substr(11);
    else return SDL_APP_FAILURE;
  }
  ErrorDialog::headless = (args.size() > 1 && std::string_view(args[1]) == "--precompile")
      || std::ranges::contains(args, std::string_view("--headless"));
  return guarded([&] { return initialize(state, static_cast<int>(args.size()), args.data()); });
}

SDL_AppResult SDLCALL SDL_AppEvent(void* state, SDL_Event* event) {
  return guarded([&] {
    if (!state || !event) return SDL_APP_CONTINUE;
    auto& session = *static_cast<Session*>(state);
    auto* app     = session.app.get();
    if (event->type == SDL_EVENT_QUIT || event->type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) return SDL_APP_SUCCESS;
    if (!app || app->headless) return SDL_APP_CONTINUE;
    auto* fps = EFpsController::GetInstance();
    if (event->type == SDL_EVENT_KEY_DOWN || event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ||
        event->type == SDL_EVENT_MOUSE_BUTTON_DOWN || event->type == SDL_EVENT_JOYSTICK_BUTTON_DOWN) app->initial_screen = false;
    if (event->type == SDL_EVENT_KEY_DOWN) {
      auto const key = event->key.scancode;
      if (key == SDL_SCANCODE_F12) return event->key.repeat ? SDL_APP_CONTINUE : SDL_APP_SUCCESS;
      if (key == SDL_SCANCODE_PRINTSCREEN) {
        if (!event->key.repeat) app->screenshot = true;
        return SDL_APP_CONTINUE;
      }
      if ((key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_KP_ENTER) && (event->key.mod & SDL_KMOD_ALT)) {
        if (!event->key.repeat) {
          session.core.input.clear_key(SDL_SCANCODE_LALT);
          session.core.input.clear_key(SDL_SCANCODE_RALT);
          if (session.in_slack) session.pending_fullscreen = true;
          else if (!session.core.window.toggle_fullscreen()) SDL_Log("Fullscreen change failed: %s", SDL_GetError());
          fps->ResetPacing();
        }
        return SDL_APP_CONTINUE;
      }
    }
    if (
      event->type == SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED
      && event->display.displayID == session.core.window.display_id()
    ) {
      session.core.metrics = session.core.window.metrics();
      fps->ResetPacing();
    }
    if (session.core.window.refresh_metrics(*event, session.core.metrics)) {
      if (session.in_slack) session.pending_resize = true;
      else {
        auto& m = session.core.metrics;
        EDirectGraphics::GetInstance()->resize(m.pixel_width, m.pixel_height, m.display_scale);
      }
      fps->ResetPacing();
    }
    if(!session.core.overlay.event(*event)) EDirectInput::GetInstance()->OnEvent(*event);
    if (event->type == SDL_EVENT_WINDOW_FOCUS_LOST || event->type == SDL_EVENT_WINDOW_FOCUS_GAINED)
      fps->ResetPacing();
    return SDL_APP_CONTINUE;
  });
}

SDL_AppResult SDLCALL SDL_AppIterate(void* state) {
  auto* app = static_cast<Session*>(state)->app.get();
  return guarded([&] {
    if (!app->headless) {
      auto* fps     = EFpsController::GetInstance();
      auto  focused = [&] {
        auto w = GetForegroundWindow();
        return app->sampling || (w && w == app->main_window);
      };
      if (!focused()) {
        fps->ResetPacing();
        SDL_WaitEventTimeout(nullptr, 10);
        return SDL_APP_CONTINUE;
      }
      if (static_cast<Session*>(state)->updates.poll(app->main_window, app->initial_screen)) return SDL_APP_SUCCESS;
      SDL_AppResult result = SDL_APP_CONTINUE;
      SDL_Event     event{};
      auto*         meter = app->sampling ? woo::Profile::get() : nullptr;
      auto          stamp = [&] { return meter ? meter->sample() : std::int64_t{}; };
      auto          slot  = stamp();
      auto&         host  = *static_cast<Session*>(state);
      auto&         core  = host.core;
      auto*         gfx   = EDirectGraphics::GetInstance();
      auto&         session = gfx->session;
      app->sync_display_hz  = app->backend_request.vsync ? core.metrics.rate.hz : 0;
      if (!core.pacer.present_throttled({app->sync_display_hz, static_cast<double>(fps->GetFps()), fps->IsFastMode()}))
        session.wait_for_slot();
      auto drain = stamp();
      auto& frames = host.retired;
      auto         wait = stamp();
      std::int64_t maintenance{};
      {
        struct SlackGuard {
          bool& flag;
          ~SlackGuard() { flag = false; }
        } slack{host.in_slack};
        host.in_slack = true;
        fps->WaitForSample([&] {
          auto  start    = stamp();
          auto* graphics = EDirectGraphics::GetInstance();
          bool  progress = (graphics && graphics->session.drain_retired_step()) || frames.drain_one();
          maintenance   += stamp() - start;
          if (progress) return true;
          if (SDL_WaitEventTimeout(&event, 1)) {
            start        = stamp();
            result       = SDL_AppEvent(state, &event);
            maintenance += stamp() - start;
          }
          return result == SDL_APP_CONTINUE;
        });
      }
      auto events = stamp();
      while (result == SDL_APP_CONTINUE && SDL_PollEvent(&event)) result = SDL_AppEvent(state, &event);
      if (meter) {
        meter->slot_ticks  = drain - slot;
        meter->wait_ticks  = events - wait - maintenance;
        meter->drain_ticks = wait - drain + stamp() - events + maintenance;
      }
      if (result != SDL_APP_CONTINUE) return result;
      if (std::exchange(host.pending_fullscreen, false)) {
        if (!core.window.toggle_fullscreen()) SDL_Log("Fullscreen change failed: %s", SDL_GetError());
        fps->ResetPacing();
      }
      if (std::exchange(host.pending_resize, false)) {
        auto& m = core.metrics;
        gfx->resize(m.pixel_width, m.pixel_height, m.display_scale);
        fps->ResetPacing();
      }
      if (!focused()) return SDL_APP_CONTINUE;
    }
    if (app->Iterate()) return SDL_APP_CONTINUE;
    return (app->headless || app->sampling) && app->exit_code ? SDL_APP_FAILURE : SDL_APP_SUCCESS;
  });
}

void SDLCALL SDL_AppQuit(void* state, SDL_AppResult) {
  std::unique_ptr<Session> session(static_cast<Session*>(state));
	if (!session) return;
	session->profile.report();
	if (auto* app = session->app.get()) {
		if (app->headless && !app->frames)
			std::puts("headless frames=0 scene=-1 package_objects=0 script_threads=0 state=startup_failed");
		guarded([&] { app->Finish(); return SDL_APP_SUCCESS; });
	}
  auto& core=session->core;
  core.quiesce();
  while(core.step()!=Step::empty){
    switch(release_step(core)){
    case Step::application: session->app.reset(); break;
    case Step::logger: ELogger::DeleteInstance(); break;
    case Step::window: break; // RAII, after all consumers and before context.log
    default: std::terminate();
    }
  }
  DnhConfiguration::DeleteInstance();
}
