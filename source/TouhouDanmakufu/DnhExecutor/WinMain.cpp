#include "../../GcLib/gstd/Order.hpp"
#include <csetjmp>
#include <fstream>
#include "GcLibImpl.hpp"
#include "../Common/BackendSettings.hpp"
#include <filesystem>
#include <SDL3/SDL.h>
#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL_main.h>
#include "../../GcLib/gstd/EngineServices.hpp"
#include "../../GcLib/gstd/BatchContext.hpp"
import dnh.engine.platform;

extern "C" {
__declspec(dllexport) DWORD NvOptimusEnablement                  = 1;
__declspec(dllexport) DWORD AmdPowerXpressRequestHighPerformance = 1;
}

bool precompile(std::string_view input, bool both);

namespace {
using engine::session::Step;
struct Session {
  woo::Order order;
  woo::Profile profile;
  engine::session::EngineCore core;
  gstd::script_engine::Installation install{core.runtime};
  woo::BatchContext batch{core.config.plan,core.context.jobs};
  gstd::script_machine::RetiredFrames retired;
  gstd::EngineServices services{core.context.log,core.context.jobs,core.context.audio,core.context.files,
                                &core.content,&core.pacer,&core.input,&core.pads};
  std::unique_ptr<EApplication> app;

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
	int width = config.GetScreenWidth(), height = config.GetScreenHeight();
	// The legacy size presets only scale the original canvas. Custom sizes are already in game units.
	if (width == 640 && height == 480) {
		constexpr int widths[] = {640, 800, 960, 1280, 1600, 1920};
		auto index = config.GetWindowSize();
		if (index >= 0 && index < std::ssize(widths)) {
			width = widths[index];
			height = width * 3 / 4;
		}
	}
	return {StringUtility::ConvertWideToMulti(title, CP_UTF8), width, height,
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
    EPathProperty::CreateInstance();
    struct ReleasePaths { ~ReleasePaths(){ EPathProperty::DeleteInstance(); } } paths;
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
  if (auto env = std::getenv("DNH_BACKEND")) {
    options["backend"] = env;
    strict             = true;
  }
  bool live_stage = false;
  std::vector<int> checkpoints;
  int                limit = 0, stage_limit = 0;
  std::map<int, int> keys;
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
      if (++i >= argc) return SDL_APP_FAILURE;
      char* end = nullptr;
      long n = strtol(argv[i], &end, 10);
      if (*end || n <= 0 || n == INT_MAX) return SDL_APP_FAILURE;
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
      if (arg.starts_with("--backend=")) strict = true;
      if (arg.starts_with("--mute=") && arg != "--mute=0" && arg != "--mute=1") return SDL_APP_FAILURE;
      if (arg.starts_with("--vsync=") && arg != "--vsync=0" && arg != "--vsync=1") return SDL_APP_FAILURE;
      if (arg.starts_with("--gpu=") && !backend_settings::known_gpu(arg.substr(6))) return SDL_APP_FAILURE;
      auto split                                     = arg.find('=');
      options[std::string(arg.substr(2, split - 2))] = arg.substr(split + 1);
    } else if (arg == "--frames" || arg == "--stage-frames" || arg == "--checkpoint" || arg == "--warp-from") {
      if (++i >= argc) return SDL_APP_FAILURE;
      char* end = nullptr;
      long  n   = strtol(argv[i], &end, 10);
      if (*end || n <= 0 || n == INT_MAX) return SDL_APP_FAILURE;
      if(arg=="--checkpoint") { checkpoints.push_back(n);continue; }
      (arg == "--warp-from" ? warp_from : arg == "--frames" ? limit : stage_limit) = n;
    } else if (arg == "--keys") {
      if (++i >= argc) return SDL_APP_FAILURE;
      std::ifstream                    file{std::filesystem::path(reinterpret_cast<char8_t const*>(argv[i]))};
      std::map<std::string, int> const ids{
        { "SHOT",  EDirectInput::KEY_SHOT},
        { "BOMB",  EDirectInput::KEY_BOMB},
        {   "UP",    EDirectInput::KEY_UP},
        { "DOWN",  EDirectInput::KEY_DOWN},
        { "LEFT",  EDirectInput::KEY_LEFT},
        {"RIGHT", EDirectInput::KEY_RIGHT},
        {   "OK",    EDirectInput::KEY_OK}
      };
      int         frame;
      std::string key;
      // A one-based menu frame and a virtual key name per tap.
      while (file >> std::ws && !file.eof()) {
        if (!(file >> frame >> key) || frame <= 0 || !ids.contains(key) || !keys.emplace(frame, ids.at(key)).second)
          return SDL_APP_FAILURE;
      }
      if (!file.eof() || keys.empty()) return SDL_APP_FAILURE;
    }
  }
  if ((!warp && !dump.empty()) || (!headless && (warp || (!sampling && (!keys.empty() || stage_limit))))) return SDL_APP_FAILURE;
  if ((sampling && (!live_stage || keys.empty())) || (pulse && !sampling))return SDL_APP_FAILURE;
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
  BackendRequest request{options["backend"], strict, options["gpu_boost"] != "0"};
  if (request.name.empty()) request.name = "auto";
  auto wc = configure(*config);
  request.offscreen = warp;
  request.vsync = backend_settings::enabled(options["vsync"]);
  if (options["gpu"] == "integrated") request.gpu = gfx::gpu_preference::integrated;
  if (options["gpu"] == "high_performance") request.gpu = gfx::gpu_preference::high_performance;
  auto const flags = graphics_backends::window_flags(request.name);
  wc.flags         = flags.value_or(0);
  bool const known = flags.has_value();
  if (!known && strict) {
    std::fprintf(stderr, "Unknown backend: %s\n", request.name.c_str());
    return SDL_APP_FAILURE;
  }
  engine::session::Config snapshot{headless,sampling || backend_settings::enabled(options["mute"]),plan,jit};
  snapshot.window=wc;
  auto root=PathProperty::GetModuleDirectory();
  if(disk_cache)snapshot.scripts=root+L"dnh_script_cache";
  if(auto const* dir=_wgetenv(L"DNH_SHADER_CACHE")){
    if(std::wstring_view(dir)!=L"off")snapshot.shaders=dir;
  }else if(!headless)snapshot.shaders=root+L"dnh_shader_cache";
  snapshot.backend=std::move(request);
  auto filter=options["filter"];
  if (filter == "integer_nearest") snapshot.present.filter = gfx::present_filter::integer_nearest;
  else if (filter == "compat_bilinear") snapshot.present.filter = gfx::present_filter::compat_bilinear;
  else if (filter == "bicubic_lanczos") snapshot.present.filter = gfx::present_filter::bicubic_lanczos;
  snapshot.present.enable_cas = options["cas"] == "1";
  if (options["fxaa"] == "1") snapshot.present.aa = gfx::present_aa::fxaa;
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
  EPathProperty::CreateInstance();
  if(!claim(core,Step::paths))return SDL_APP_FAILURE;
  session->app=std::make_unique<EApplication>();
  auto* app=session->app.get();
  app->owner=&core;
  if(!claim(core,Step::application))return SDL_APP_FAILURE;
  auto effective=core.config.backend;
  if (window_fallback) {
    std::fprintf(stderr, "Configured backend %s window unavailable, falling back to auto\n", effective.name.c_str());
    Logger::WriteTop(L"Configured backend window unavailable, falling back to auto");
    effective.name = "auto";
  } else if (!known) {
    std::fprintf(stderr, "Unknown configured backend: %s, falling back to auto\n", effective.name.c_str());
    Logger::WriteTop(L"Unknown configured backend, falling back to auto");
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
  app->present = core.config.present;
  app->live_stage = live_stage;
  app->checkpoints=std::move(checkpoints);
  app->stage_limit = stage_limit;
  app->frame_limit = limit ? limit : stage_limit ? 3000 : 300;
  app->keys        = std::move(keys);
  app->started     = timeGetTime();
  auto window      = static_cast<HWND>(session->core.window.native_handle());
  if (window) {
    if (!config->IsMouseVisible()) SDL_HideCursor();
    session->core.metrics = session->core.window.metrics();
    auto const& info = session->core.metrics;
    Logger::WriteTop(
      StringUtility::Format(
        L"SDL window=%dx%d pixels=%dx%d logical=%dx%d refresh=%.3f Hz ratio=%.3f",
        info.width,
        info.height,
        info.pixel_width,
        info.pixel_height,
        config->GetScreenWidth(),
        config->GetScreenHeight(),
        info.rate.hz,
        info.rate.ticks_ratio
      )
    );
  }
  if (window) app->initial_dpi = session->core.metrics.display_scale;
  if (!app->Start(window)) return SDL_APP_FAILURE;
  if (window && !session->core.window.show()) return SDL_APP_FAILURE;
  return SDL_APP_CONTINUE;
}

template<class action>
auto guarded(action fn) -> SDL_AppResult {
  try {
    return fn();
  } catch (std::exception const& ex) {
    std::fprintf(stderr, "executor: %s\n", ex.what());
    Logger::WriteTop(StringUtility::ConvertMultiToWide(ex.what()));
  } catch (gstd::wexception& ex) {
    std::fprintf(stderr, "executor: %ls\n", ex.what());
    Logger::WriteTop(ex.what());
  } catch (...) { SDL_Log("Unhandled executor exception"); }
  return SDL_APP_FAILURE;
}
}  // namespace

SDL_AppResult SDLCALL SDL_AppInit(void** state, int argc, char** argv) {
  return guarded([&] { return initialize(state, argc, argv); });
}

SDL_AppResult SDLCALL SDL_AppEvent(void* state, SDL_Event* event) {
  auto& session = *static_cast<Session*>(state);
  auto* app     = session.app.get();
  if (event->type == SDL_EVENT_QUIT || event->type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) return SDL_APP_SUCCESS;
  if (app->headless) return SDL_APP_CONTINUE;
  if (event->type == SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED) {
    session.core.metrics = session.core.window.metrics();
    EFpsController::GetInstance()->ResetPacing();
  }
  if (
    event->type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED
    || event->type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED
    || event->type == SDL_EVENT_WINDOW_DISPLAY_CHANGED
  ) {
    session.core.window.refresh_metrics(*event, session.core.metrics);
    auto& m = session.core.metrics;
    EDirectGraphics::GetInstance()->resize(m.pixel_width, m.pixel_height, m.display_scale);
    EFpsController::GetInstance()->ResetPacing();
  }
  EDirectInput::GetInstance()->OnEvent(*event);
  if (event->type == SDL_EVENT_WINDOW_FOCUS_LOST || event->type == SDL_EVENT_WINDOW_FOCUS_GAINED)
    EFpsController::GetInstance()->ResetPacing();
  if (event->type == SDL_EVENT_KEY_DOWN && !event->key.repeat) {
    auto const key = event->key.scancode;
    if (key == SDL_SCANCODE_F12) return SDL_APP_SUCCESS;
    if (key == SDL_SCANCODE_PRINTSCREEN) app->screenshot = true;
    if ((key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_KP_ENTER) && (event->key.mod & SDL_KMOD_ALT)) {
      if (!session.core.window.toggle_fullscreen()) SDL_Log("Fullscreen change failed: %s", SDL_GetError());
    }
  }
  return SDL_APP_CONTINUE;
}

SDL_AppResult SDLCALL SDL_AppIterate(void* state) {
  auto* app = static_cast<Session*>(state)->app.get();
  return guarded([&] {
    if (!app->headless) {
      auto* fps     = EFpsController::GetInstance();
      auto  focused = [&] {
        auto window = GetForegroundWindow();
        return app->sampling || (window && window == app->main_window);
      };
      if (!focused()) {
        fps->ResetPacing();
        SDL_WaitEventTimeout(nullptr, 10);
        return SDL_APP_CONTINUE;
      }
      SDL_AppResult result = SDL_APP_CONTINUE;
      SDL_Event     event{};
      // Consume a DXGI slot exactly once per Present, including after skipped ticks.
      auto& session = EDirectGraphics::GetInstance()->session;
      app->sync_display_hz = app->backend_request.vsync ? static_cast<Session*>(state)->core.metrics.rate.hz : 0;
      // On slow displays defer the slot until we know a frame will reach the swap chain.
      if (!app->sync_display_hz || app->sync_display_hz >= fps->GetFps() * .98) session.wait_for_slot();
      // Keep making bounded progress even on uncapped frames with no slack.
      for (int step = 0; step < 8 && session.drain_retired_step(); ++step) {}
      auto& frames=static_cast<Session*>(state)->retired;
      frames.drain_one();
      // Bound each wait to 1 ms. The pacer reserves the final 2 ms for timer alignment.
      fps->WaitForSample([&] {
        auto* graphics = EDirectGraphics::GetInstance();
        if (graphics && graphics->session.drain_retired_step()) return true;
        if(frames.drain_one())return true;
        if (SDL_WaitEventTimeout(&event, 1)) result = SDL_AppEvent(state, &event);
        return result == SDL_APP_CONTINUE;
      });
      // Drain arrivals during the final timer wait before committing this frame.
      while (result == SDL_APP_CONTINUE && SDL_PollEvent(&event)) result = SDL_AppEvent(state, &event);
      if (result != SDL_APP_CONTINUE) return result;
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
    case Step::paths: EPathProperty::DeleteInstance(); break;
    case Step::logger: ELogger::DeleteInstance(); break;
    case Step::window: break; // RAII, after all consumers and before context.log
    default: std::terminate();
    }
  }
  DnhConfiguration::DeleteInstance();
}
