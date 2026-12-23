#include "app.hpp"
Journal journal;

void Journal::write(std::wstring const& text, Level level, bool script) const {
  if (sink)
    sink->write_wide(
      script ? text : engine::log::sanitize_message(text, PathProperty::get_module_directory()),
      level,
      script ? "script" : "app"
    );
}

void Journal::report(std::wstring const& message) {
  std::scoped_lock lock(gate);
  if (problem.empty()) problem = message;
}

std::wstring Journal::take() {
  std::scoped_lock lock(gate);
  return std::exchange(problem, {});
}

void output(std::string_view text) {
  auto handle = GetStdHandle(STD_OUTPUT_HANDLE);
  while (!text.empty()) {
    DWORD n{};
    if (
      !WriteFile(handle, text.data(), static_cast<DWORD>(std::min<std::size_t>(text.size(), MAXDWORD)), &n, nullptr)
      || !n
    )
      break;
    text.remove_prefix(n);
  }
}

bool Journal::dialog(std::wstring const& msg) {
  if (headless) return false;
  auto const       text = engine::text::to_utf8(msg).value_or("Unknown error");
  auto const       log  = PathProperty::get_module_directory() + PathProperty::get_module_name() + L".log";
  auto const       path = GetFileAttributesW(log.c_str()) == INVALID_FILE_ATTRIBUTES
                          ? std::string{}
                          : engine::text::to_utf8(log).value_or("");
  std::string_view body(text);
  auto             take_line = [&] {
    auto line = body.substr(0, body.find_first_of("\r\n"));
    body.remove_prefix(line.size());
    while (!body.empty() && (body.front() == '\r' || body.front() == '\n')) body.remove_prefix(1);
    return line;
  };
  auto const first   = take_line();
  bool const split   = !body.empty() && first.size() <= 120;
  auto const summary = split ? take_line() : first;
  return engine::platform::show_error_dialog(
           {.heading    = split ? first : "Application error",
            .summary    = summary,
            .details    = body,
            .log_path   = path,
            .owner_hwnd = window}
         )
      == engine::platform::DialogAction::closed;
}

bool mount(rt::VfsHost& files, std::wstring const& path, std::uint64_t* confirmed) {
  std::wstring conflict;
  auto         mounted = files.mount(path, conflict, confirmed);
  if (mounted) return true;
  if (conflict.empty()) {
    auto reason = L"unknown";
    switch (mounted.error()) {
    case engine::error::invalid_argument    : reason = L"invalid_argument"; break;
    case engine::error::invalid_handle      : reason = L"invalid_handle"; break;
    case engine::error::invalid_stream      : reason = L"invalid_stream"; break;
    case engine::error::unsupported_format  : reason = L"unsupported_format"; break;
    case engine::error::read_failed         : reason = L"read_failed"; break;
    case engine::error::platform_unavailable: reason = L"platform_unavailable"; break;
    case engine::error::seek_failed         : reason = L"seek_failed"; break;
    }
    warn(L"Archive mount failed [" + PathProperty::reduce_module_directory(path) + L"] " + reason);
    return false;
  }
  auto log =
    std::format(L"archive file entry already exists[{}]", PathProperty::reduce_module_directory(conflict).c_str());
  warn(log);
  return false;
}

rt::ClientServices client_services(rt::VfsHost& files) {
  using Profile = telemetry::Profile;
  rt::ClientServices ports{
    .files = &files, .hooks = telemetry::script_hooks(), .seed = telemetry::Order::clock_seed(timeGetTime())
  };
  ports.event.emplace([](int type, std::size_t count) {
    telemetry::Order::mark(telemetry::Order::event, type, count);
  });
  ports.error.emplace([](std::wstring const& message) { journal.write(message, Level::error); });
  ports.observe = [](std::uint32_t word) { telemetry::Order::mark(telemetry::Order::random, word); };
  ports.log.emplace([](std::wstring const& text) { journal.write(text, Level::info, true); });
  ports.enter.emplace([](bool compile) -> std::uint8_t {
    auto* p = Profile::get();
    if (!p) return 0;
    auto previous = static_cast<std::uint8_t>(p->active);
    p->enter(compile ? Profile::compile : Profile::preprocess);
    return previous;
  });
  ports.leave.emplace([](std::uint8_t previous) {
    if (auto* p = Profile::get()) p->enter(static_cast<Profile::Phase>(previous));
  });
  ports.warn.emplace([](std::wstring const& message) { warn(message); });
  return ports;
}

// Only inspect driver availability. Power policy remains under driver control.
auto probe_nvapi() -> void {
  auto module = LoadLibraryExW(L"nvapi64.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  if (!module) return;
  using query_type               = void* (*)(unsigned);
  using call_type                = int    (*)();
  auto                     query = std::bit_cast<query_type>(GetProcAddress(module, "nvapi_QueryInterface"));
  if (query) {
    auto init   = std::bit_cast<call_type>(query(0x0150e828u));
    auto unload = std::bit_cast<call_type>(query(0xd22bdd7eu));
    if (init && unload && init() == 0) unload();
  }
  FreeLibrary(module);
}

Application::Application(engine::session::EngineCore& owner, Configuration& settings):
  core(owner),
  config(settings),
  graphics([] {
    engine::session::RenderHooks hooks;
    hooks.failure.emplace([](std::wstring const& message) { journal.report(message); });
    hooks.message.emplace([](std::string const& message, bool warning) {
      journal.write(
        engine::text::from_utf8(message).value_or(L"Invalid diagnostic"), warning ? Level::warn : Level::info
      );
    });
    hooks.submitted.emplace([](std::size_t passes) { telemetry::Order::mark(telemetry::Order::submit, passes); });
    hooks.profiling.emplace([] { return telemetry::Profile::get() != nullptr; });
    hooks.probe.emplace([] { probe_nvapi(); });
    hooks.render_drill  = telemetry::enabled(L"DNH_RENDER_DRILL");
    hooks.profile_probe = telemetry::enabled(L"DNH_PROFILE_PROBE");
    return hooks;
  }()),
  textures(engine::Callback<void(std::wstring const&)>([](auto const& name) {
    journal.write(L"TextureManager: Texture released. [" + PathProperty::reduce_module_directory(name) + L"]");
  })) {}

using engine::session::Step;

Step release_step(engine::session::EngineCore& owner) {
  auto step = owner.pop();
#ifdef DNH_SESSION_TEST
  extern void session_release(unsigned);
  session_release(static_cast<unsigned>(step));
#endif
  return step;
}

bool claim(engine::session::EngineCore& owner, Step step) {
  if (!owner.acquired(step)) return false;
#ifdef DNH_SESSION_TEST
  extern bool session_checkpoint(unsigned);
  return session_checkpoint(static_cast<unsigned>(step));
#else
  return true;
#endif
}

bool Application::start(HWND window) {
  main_window    = window;
  journal.window = window;
  running        = true;
  journal.write(L"Initializing application.");
  if (!claim(core, Step::files) || !core.context.jobs.start()) return false;
  files.bind(core.context.jobs, core.context.files, &core.content);
  if (!core.config.scripts.empty()) engine::script::CompiledScript::prime_cache();
  if (!claim(core, Step::timing)) return false;
  timing.bind(&core.pacer);
  automatic = config.get_fps_type() == Configuration::FPS_AUTO;
  if (!automatic) timing.rate = config.get_fps_type();
  if (!claim(core, Step::graphics)) return false;
  graphics.bind(core.output);
  if (!headless) graphics.overlay = &core.overlay;
  if (!headless || warp)
    graphics.warmup.configure(
      core.context.jobs, core.content, core.context.files, PathProperty::get_module_directory()
    );
  graphics.request                   = backend_request;
  graphics.dpi                       = initial_dpi;
  graphics.shader_cache.directory    = core.config.shaders;
  graphics.device.shader_cache       = &graphics.shader_cache;
  graphics.device.prefer_warp        = warp && backend_request.gpu == gfx::gpu_preference::automatic;
  graphics.device.gpu                = backend_request.gpu;
  graphics.device.allow_tearing      = !backend_request.vsync;
  graphics.device.enable_debug_layer = warp;
  graphics.sprite_filter             = sprite_filter;
  graphics.present                   = present;
  engine::session::Extent logical{config.get_screen_width(), config.get_screen_height()};
  RECT                    client{0, 0, logical.width, logical.height};
  if (window && !GetClientRect(window, &client)) return false;
  {
    telemetry::Part init(telemetry::Profile::device);
    if (!graphics.open(window, logical, {static_cast<int>(client.right), static_cast<int>(client.bottom)}))
      return false;
  }
  api.backup2.reset(logical, std::nullopt);
  if (graphics.active()) graphics.reset_state(api.backup3.view());
  if (warp_scale > 1) {
    graphics.resize(
      static_cast<unsigned>(logical.width * warp_scale), static_cast<unsigned>(logical.height * warp_scale)
    );
    if (graphics.failed) return false;
  }
  if (window) {
    auto instance = GetModuleHandleW(nullptr);
    auto load     = [&](int cx, int cy) {
      return static_cast<HICON>(
        LoadImageW(instance, MAKEINTRESOURCEW(IDI_ICON), IMAGE_ICON, cx, cy, LR_DEFAULTCOLOR | LR_SHARED)
      );
    };
    if (auto big = load(GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON)))
      SendMessageW(window, WM_SETICON, ICON_BIG, std::bit_cast<LPARAM>(big));
    if (auto small = load(GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON)))
      SendMessageW(window, WM_SETICON, ICON_SMALL, std::bit_cast<LPARAM>(small));
  }
  if (!claim(core, Step::textures)) return false;
  files.subscribe(&textures);
  for (int i = -1; i < 3; ++i) {
    std::wstring name = i < 0 ? game::Services::TARGET_TRANSITION : api.get_reserved_render_target_name(i);
    auto         tex  = image(name, engine::dx::ImageRequest::target);
    if (!tex) return false;
    textures.add(name, tex);
  }
  if (!claim(core, Step::shaders)) return false;
  if (graphics.active()) {
    telemetry::Part init(telemetry::Profile::shader);
    std::string     code(rt::skin_source());
    if (!shader(L"__NAME_DEFAULT_SKINNED_MESH__", &code)) {
      journal.report(programs.last_error());
      return false;
    }
  }
  if (!claim(core, Step::meshes) || !claim(core, Step::text) || !claim(core, Step::sound)) return false;
  {
    telemetry::Part init(telemetry::Profile::audio);
    if (!start_audio()) return false;
  }
  if (!claim(core, Step::input)) return false;
  input.state = &core.input;
  input.pads  = &core.pads;
  if (!input.initialize(window != nullptr)) warn(L"SDL gamepad initialization failed");
  reset_keys();
  if (!claim(core, Step::tasks)) return false;
  connect();
  if (!claim(core, Step::system)) return false;
  reset();
  journal.write(L"Application initialized.");
  return true;
}

void Application::connect() {
  api.services = {&textures, sounds.get(), &graphics, &input, &api.backup3, &api.backup2};
  api.client   = client_services(files);
  api.jobs     = &core.context.jobs;
  api.plan     = core.config.plan;
  api.pad      = config.get_pad_index();
  if (auto* observer = telemetry::Order::active()) {
    api.trace         = &trace;
    api.trace->scalar = observer->scalar;
    api.trace->notify.emplace([observer](bool detail, game::Trace::Kind kind, std::uint64_t a, std::uint64_t b) {
      if (detail) observer->observe(kind, a, b);
      else telemetry::Order::mark(static_cast<telemetry::Order::Kind>(kind), a, b);
    });
    api.observe.emplace([](engine::session::VertexStream s) {
      telemetry::Order::mark(telemetry::Order::draw, static_cast<int>(s.primitive), s.count);
    });
  }
  if (telemetry::Profile::get()) api.profile = &counters;
  api.phase.emplace([this](int phase) {
    measure.reset();
    if (phase) measure.emplace(phase == 1 ? telemetry::Profile::objects : telemetry::Profile::collisions);
    if (auto* p = telemetry::Profile::get(); p && !phase) {
      auto v              = std::exchange(counters, {});
      p->moved           += v.moved;
      p->deferred        += v.deferred;
      p->parallel        += v.parallel;
      p->passive         += v.passive;
      p->motion_fallback += v.motion_fallback;
      p->candidates      += v.candidates;
      p->batches         += v.batches;
      for (std::size_t i = 0; i < std::min(v.slow_types.size(), p->slow_types.size()); ++i)
        p->slow_types[i] += v.slow_types[i];
    }
  });

  api.info.emplace([](auto const& message) { journal.write(message); });
  api.failure.emplace([](auto const& message) { journal.report(message); });
  api.error.emplace([] { return journal.take(); });
  if (main_window) api.dialog.emplace([](auto const& message) { journal.dialog(message); });
  api.action.emplace([this](game::Action op) {
    using enum game::Action;
    switch (op) {
    case clear_keys    : this->clear_keys(); break;
    case reset_keys    : this->reset_keys(); break;
    case reset_input   : this->reset_input(); break;
    case reset_archives: files.clear(); break;
    case clear_sounds:
      if (!sounds->clear()) warn(L"Audio stop failed.");
      break;
    case clear_shaders: {
      programs.clear();
      decltype(effects) old;
      std::scoped_lock  lock(shader_gate);
      old.swap(effects);
      break;
    }
    case begin_clear: this->begin(); break;
    case begin      : this->begin(false); break;
    case end        : this->end(); break;
    case reset_view : graphics.set_viewport({0, 0, graphics.width, graphics.height}); break;
    case reset_fpu  : __asm__ volatile("finit"); break;
    }
  });
  api.mount.emplace([this](auto const& path, auto* epoch) { return mount(files, path, epoch); });
  api.map_key.emplace([this](int id, engine::input::VirtualKey value) { bindings.insert_or_assign(id, value); });
  api.target_key.emplace([this](int code) {
    return std::ranges::any_of(bindings, [&](auto& v) { return v.second.get_key_code() == code; });
  });
  api.key.emplace([this](int id) {
    auto it = bindings.find(id);
    return it == bindings.end() ? nullptr : &it->second;
  });
  api.mouse.emplace([this] {
    POINT pt{};
    if (main_window && GetCursorPos(&pt) && ScreenToClient(main_window, &pt))
      return engine::math::Vec2{static_cast<float>(pt.x), static_cast<float>(pt.y)};
    return engine::math::Vec2{};
  });
  api.fps.emplace([this](bool work_fps) { return work_fps ? timing.stats.work_fps : fps(); });
  api.fast.emplace([this](int code) { fast_key = code; });
  api.clock.emplace([](bool seed) { return seed ? telemetry::Order::clock_seed(timeGetTime()) : timeGetTime(); });
  api.date.emplace([] {
    SYSTEMTIME n{};
    GetLocalTime(&n);
    return engine::stg::ReplayDate{
      n.wYear, n.wMonth, n.wDayOfWeek, n.wDay, n.wHour, n.wMinute, n.wSecond, n.wMilliseconds
    };
  });

  api.slow.emplace([this](bool add, auto slow) {
    if (add) clocks.add(slow);
    else clocks.remove([&](auto& s) { return s.lock() == slow; });
  });
  api.list.emplace([](auto const& path) { return game::File::get_file_path_list(path); });
  connect_assets();
}

void Application::finish() {
  running = false;
  journal.write(L"Finalizing application.");
  files.wait();
  files.shutdown();
  core.quiesce();
  while (core.step() > Step::application) {
    switch (release_step(core)) {
    case Step::system:
      system.reset();
      menu.reset();
      break;
    case Step::tasks: break;
    case Step::input: bindings.clear(); break;
    case Step::sound:
      if (sounds && !sounds->clear()) warn(L"Audio stop failed.");
      if (lifetime) {
        std::vector<engine::audio::VoiceActivity> activity;
        core.context.audio.read_activity(activity);
        output(std::format("audio_shutdown live={}\n", std::ranges::count_if(activity, [](auto const& v) {
          return v.generation != 0;
        })));
      }
      sounds.reset();
      break;
    case Step::text:
      glyphs.clear();
      fonts.clear();
      break;
    case Step::meshes: break;
    case Step::shaders:
      effects.clear();
      programs.clear();
      break;
    case Step::textures:
      api.target.reset();
      textures.clear();
      break;
    case Step::graphics:
      journal.write(L"DirectGraphics: Finalizing.");
      graphics.reset_targets();
      journal.write(L"DirectGraphics: Finalized.");
      break;
    case Step::timing:
    case Step::files : break;
    default          : std::terminate();
    }
  }
  journal.window = nullptr;
  journal.write(L"Application finalized.");
}
