module dnc.app;
import std;
import dnc.engine.core.directory;
import dnc.engine.platform.desktop;
import dnc.engine.platform.target;
import dnc.app.diagnostic;
import dnc.engine.stg.game;
import dnc.engine.script.vm;
import dnc.engine.session;
import dnc.engine.session.dx;
import dnc.engine.session.render_session;
import dnc.engine.core.utility;
import dnc.engine.core.type;

namespace chrono = std::chrono;
namespace ranges = std::ranges;
Journal journal;

auto Journal::write(std::string const& text, Level level, bool script) const -> void {
  if (sink)
    sink->write(
      script ? text : engine::log::sanitize_message(text, PathProperty::module_directory()),
      level,
      script ? "script" : "app"
    );
}

auto Journal::report(std::string const& message) -> void {
  std::scoped_lock lock{gate};
  if (problem.empty()) problem = message;
}

auto Journal::take() -> std::string {
  std::scoped_lock lock{gate};
  return std::exchange(problem, {});
}

auto Journal::dialog_log_path() const -> std::string {
  if (active_log_path.empty() || !engine::platform::desktop::exists(active_log_path)) return {};
  return active_log_path;
}

auto Journal::dialog(std::string const& msg) -> bool {
  if (suppress_dialog) return false;
  auto const       path = dialog_log_path();
  std::string_view body(msg);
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
           {.heading  = split ? first : "Application error",
            .summary  = summary,
            .details  = body,
            .log_path = path,
            .owner    = window}
         )
      == engine::platform::DialogAction::closed;
}

auto mount(rt::VfsHost& files, std::string const& path, std::uint64_t* confirmed, std::uint64_t offset) -> bool {
  std::string conflict;
  auto        mounted = files.mount(path, conflict, confirmed, offset);
  if (mounted) return true;
  if (conflict.empty()) {
    auto reason = "unknown";
    switch (mounted.error()) {
    case engine::error::invalid_argument    : reason = "invalid_argument"; break;
    case engine::error::invalid_handle      : reason = "invalid_handle"; break;
    case engine::error::invalid_stream      : reason = "invalid_stream"; break;
    case engine::error::unsupported_format  : reason = "unsupported_format"; break;
    case engine::error::read_failed         : reason = "read_failed"; break;
    case engine::error::platform_unavailable: reason = "platform_unavailable"; break;
    case engine::error::cancelled           : reason = "cancelled"; break;
    case engine::error::write_failed        : reason = "write_failed"; break;
    case engine::error::seek_failed         : reason = "seek_failed"; break;
    }
    warn("Archive mount failed [" + PathProperty::reduce_module_directory(path) + "] " + reason);
    return false;
  }
  auto log = std::format("archive file entry already exists[{}]", PathProperty::reduce_module_directory(conflict));
  warn(log);
  return false;
}

rt::ClientServices client_services(rt::VfsHost& files, engine::script::DialectProfile profile) {
  using Profile = telemetry::Profile;
  rt::ClientServices ports{
    .files = &files,
    .hooks = telemetry::script_hooks(),
    .seed  = telemetry::Order::clock_seed(engine::platform::desktop::ticks())
  };
  ports.dialect = profile;
  ports.event.emplace([](int type, std::size_t count) {
    telemetry::Order::mark(telemetry::Order::event, static_cast<std::uint64_t>(type), count);
  });
  ports.error.emplace([](std::wstring const& message) {
    journal.write(engine::text::to_utf8(message).value_or(""), Level::error);
  });
  ports.observe = [](std::uint32_t word) { telemetry::Order::mark(telemetry::Order::random, word); };
  ports.log.emplace([](std::wstring const& text) {
    journal.write(engine::text::to_utf8(text).value_or(""), Level::info, true);
  });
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
  ports.warn.emplace([](std::wstring const& message) { warn(engine::text::to_utf8(message).value_or("")); });
  return ports;
}

auto Application::start(SDL_Window* window) -> bool {
  main_window    = window;
  journal.window = window;
  running        = true;
  journal.write("Initializing application.");
  if (!claim(core, Step::files) || !core.context.jobs.start()) return false;
  files.bind(core.context.jobs, core.context.files, &core.content);
  if (!core.config.scripts.empty()) engine::script::CompiledScript::prime_cache();
  if (!claim(core, Step::timing)) return false;
  timing.bind(&core.pacer);
  automatic           = config.get_fps_type() == Configuration::fps_auto;
  timing.base_fps     = core.config.logic_fps ? core.config.logic_fps : config.get_standard_fps();
  timing.target_fps   = core.config.game_fps;
  timing.skip_rate    = config.get_skip_rate();
  timing.sx_skip      = game_mode == engine::presentation::GameMode::ph3sx_130
                     || game_mode == engine::presentation::GameMode::ph3sx
                     || game_mode == engine::presentation::GameMode::zlabel;
  timing.rate         = automatic ? 0 : config.get_fps_type();
  timing.high_refresh = present.high_refresh && !sampling && !headless;
  if (!claim(core, Step::graphics)) return false;
  graphics.bind(core.output);
  if (!headless) graphics.overlay = &core.overlay;
  if (!headless || warp)
    graphics.warmup.configure(core.context.jobs, core.content, core.context.files, PathProperty::module_directory());
  graphics.request                   = backend_request;
  graphics.dpi                       = initial_dpi;
  graphics.shader_cache.directory    = core.config.shaders;
  graphics.device.shader_cache       = graphics.shader_cache;
  graphics.device.defer_effects      = !headless;
  graphics.device.prefer_warp        = warp && backend_request.gpu == gfx::gpu_preference::automatic;
  graphics.device.hdr                = present.hdr.mode;
  graphics.device.gpu                = backend_request.gpu;
  graphics.device.allow_tearing      = !backend_request.vsync;
  graphics.device.enable_debug_layer = warp;
  graphics.sprite_filter             = sprite_filter;
  graphics.present                   = present;
  engine::session::Extent logical{config.get_screen_width(), config.get_screen_height()};
  auto                    client = logical;
  if (window && !engine::platform::desktop::client_size(window, client)) return false;
  {
    telemetry::Part init(telemetry::Profile::device);
    if (!graphics.open(window, logical, client)) return false;
  }
  api.backup2.reset(logical, std::nullopt);
  if (graphics.active()) graphics.reset_state(api.backup3.view());
  if (warp_scale > 1) {
    graphics.resize(
      static_cast<unsigned>(logical.width * warp_scale), static_cast<unsigned>(logical.height * warp_scale)
    );
    if (graphics.failed) return false;
  }
  if (window) engine::platform::set_window_icon(window, engine::platform::WindowIcon::game);
  if (!claim(core, Step::textures)) return false;
  files.subscribe(&textures);
  for (int i = -1; i < 3; ++i) {
    auto name = i < 0 ? game::Services::TARGET_TRANSITION : api.get_reserved_render_target_name(i);
    auto tex  = image(name, engine::dx::ImageRequest::target);
    if (!tex) return false;
    textures.add(name, tex);
  }
  if (!claim(core, Step::shaders)) return false;
  if (graphics.active()) {
    telemetry::Part init(telemetry::Profile::shader);
    std::string     code(rt::skin_source());
    if (!shader("__NAME_DEFAULT_SKINNED_MESH__", &code)) {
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
  if (!input.initialize(window != nullptr)) warn("SDL gamepad initialization failed");
  reset_keys();
  if (!claim(core, Step::tasks)) return false;
  connect();
  if (!start_system()) return false;
  journal.write("Application initialized.");
  return true;
}

auto Application::connect() -> void {
  api.services     = {&textures, sounds.get(), &graphics, &input, &api.backup3, &api.backup2};
  api.client       = client_services(files, dialect);
  api.client.saves = &core.saves;
  if (main_window && !headless && !sampling)
    api.client.message.emplace([](auto title, auto body, std::uint32_t flags) {
      return engine::platform::show_script_dialog({.title = title, .body = body, .flags = flags});
    });
  api.standard_fps = config.get_standard_fps();
  engine::dx::configure_device(api);
  api.jobs = &core.context.jobs;
  api.plan = core.config.plan;
  api.pad  = config.get_pad_index();
  if (auto* observer = telemetry::Order::active()) {
    api.trace         = &trace;
    api.trace->scalar = observer->scalar;
    api.trace->notify.emplace([observer](bool detail, game::Trace::Kind kind, std::uint64_t a, std::uint64_t b) {
      if (detail) observer->observe(kind, a, b);
      else telemetry::Order::mark(static_cast<telemetry::Order::Kind>(kind), a, b);
    });
    api.observe.emplace([](engine::session::VertexStream s) {
      telemetry::Order::mark(
        telemetry::Order::draw, static_cast<std::uint64_t>(s.primitive), static_cast<std::uint64_t>(s.count)
      );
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
      for (std::size_t i = 0; i < ranges::min(v.slow_types.size(), p->slow_types.size()); ++i)
        p->slow_types[i] += v.slow_types[i];
    }
  });

  api.info.emplace([](auto const& message) { journal.write(message); });
  api.failure.emplace([](auto const& message) { journal.report(message); });
  api.error.emplace([] { return journal.take(); });
  if (main_window && !sampling) api.dialog.emplace([](auto const& message) { journal.dialog(message); });
  api.action.emplace([this](game::Action op) {
    using enum game::Action;
    switch (op) {
    case clear_keys    : this->clear_keys(); break;
    case reset_keys    : this->reset_keys(); break;
    case reset_input   : this->reset_input(); break;
    case reset_archives: files.clear(); break;
    case clear_sounds:
      if (!sounds->clear()) warn("Audio stop failed.");
      break;
    case clear_shaders: {
      programs.clear();
      decltype(effects) old;
      std::scoped_lock  lock{shader_gate};
      old.swap(effects);
      break;
    }
    case begin_clear: this->begin(); break;
    case begin      : this->begin(false); break;
    case end        : this->end(); break;
    case reset_view : graphics.set_viewport({0, 0, graphics.width, graphics.height}); break;
    case reset_fpu  : engine::platform::desktop::reset_fpu(); break;
    }
  });
  api.mount.emplace([this](auto const& path, auto* epoch) { return mount(files, path, epoch); });
  api.control.mount_at.emplace([this](std::string const& path, std::uint64_t offset) {
    return mount(files, path, nullptr, offset);
  });
  api.control.archive_paths.emplace([this](std::string const& path, bool full) {
    return files.archive_paths(path, full);
  });
  api.control.size_index.emplace([this] { return config.get_window_size(); });
  api.control.window_sizes.emplace([this] {
    std::vector<game::WindowSize> sizes;
    auto const&                   configured = config.window_size_list();
    if (!configured.empty()) {
      sizes.reserve(configured.size());
      for (auto const& extent: configured) sizes.push_back({extent.width, extent.height});
      return sizes;
    }
    auto const w = config.get_screen_width(), h = config.get_screen_height();
    for (int index = Configuration::window_size_640x480; index <= Configuration::window_size_1920x1200; ++index) {
      auto const extent = engine::presentation::resolve_window_extent({w, h, index});
      sizes.push_back({extent.width, extent.height});
    }
    return sizes;
  });
  api.control.key_mapping.emplace([this](int id) -> game::KeyMapping {
    auto const* mapping = config.key(id);
    return mapping ? game::KeyMapping{mapping->get_key_code(), mapping->get_pad_button()} : game::KeyMapping{};
  });
  api.control.default_title.emplace([this] { return default_window_title; });
  api.control.set_title.emplace([this](std::string const& title) { core.window.set_title(title); });
  api.control.focused.emplace([this] { return !main_window || engine::platform::desktop::foreground(main_window); });
  api.control.fast_mode.emplace([this] { return timing.fast; });
  api.control.process_unfocused = !pause_on_blur;
  api.control.set_unfocused.emplace([this](bool enable) { pause_on_blur = !enable; });
  api.control.update_time.emplace([this] { return last_update_time; });
  api.control.render_time.emplace([this] { return last_render_time; });
  api.control.milliseconds.emplace([] {
    return static_cast<std::int64_t>(
      chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count()
    );
  });
  api.control.snapshot.emplace([this](std::string const& path, engine::dx::Rectangle rect, int format) {
    if (!graphics.active() || path.empty()) return false;
    auto const dir = PathProperty::get_file_directory(path);
    if (!dir.empty() && !engine::vfs::create_directories(dir)) return false;
    return capture(graphics.canvas, path, gfx::Region{rect.left, rect.top, rect.right, rect.bottom}, false, format);
  });
  api.control.render_fps.emplace([this] { return timing.stats.render_fps; });
  api.control.texture_filter.emplace([this](std::optional<game::TextureFilter> filter) {
    if (!filter) {
      graphics.object_filters = {-1, -1, -1};
      return;
    }
    graphics.object_filters = {filter->minification, filter->magnification, -1};
  });
  api.map_key.emplace([this](int id, engine::input::VirtualKey value) { bindings.insert_or_assign(id, value); });
  api.target_key.emplace([this](int code) {
    return ranges::any_of(bindings, [&](auto& v) { return v.second.get_key_code() == code; });
  });
  api.key.emplace([this](int id) {
    auto it = bindings.find(id);
    return it == bindings.end() ? nullptr : &it->second;
  });
  api.mouse.emplace([this] {
    auto const cursor = engine::platform::desktop::cursor(main_window);
    if (!main_window) return cursor;
    if constexpr (!engine::target::browser) {
      if (!(graphics.fullscreen() ? graphics.display_transform : graphics.windowed_transform)) return cursor;
    }
    // SDL maps browser pointers to physical window pixels, including the bars.
    auto const rect   = graphics.presentation_rect({core.metrics.pixel_width, core.metrics.pixel_height});
    auto const [x, y] = graphics.screen_point(rect, cursor);
    return engine::math::Vec2{static_cast<float>(x), static_cast<float>(y)};
  });
  api.fps.emplace([this](bool work_fps) { return work_fps ? timing.stats.work_fps : fps(); });
  api.fast.emplace([this](int code) { fast_key = code; });
  api.clock.emplace([](bool seed) {
    return seed ? telemetry::Order::clock_seed(engine::platform::desktop::ticks()) : engine::platform::desktop::ticks();
  });
  api.date.emplace([] { return engine::platform::desktop::local_time(); });
  // Inject the same external readings into all three offscreen order-trace baselines.
  // Keep the real profiler and budget clocks independent of this script-facing clock.
  if (headless && telemetry::Order::active() && telemetry::enabled("DNC_ORDER_FIXED_TIME")) {
    auto const milliseconds = [this] {
      namespace chrono = std::chrono;
      return chrono::duration_cast<chrono::milliseconds>(
               chrono::duration<double>{static_cast<double>(frames) / timing.base_fps}
      )
        .count();
    };
    api.control.milliseconds.emplace(milliseconds);
    api.control.update_time.emplace([] { return std::int64_t{}; });
    api.control.render_time.emplace([] { return std::int64_t{}; });
    api.fps.emplace([this](bool) { return static_cast<float>(timing.base_fps); });
    api.clock.emplace([milliseconds](bool seed) {
      auto const ticks = static_cast<std::uint32_t>(milliseconds());
      return seed ? telemetry::Order::clock_seed(ticks) : ticks;
    });
    // Unix epoch, Thursday, using the legacy Sunday-based weekday number.
    api.date.emplace([] { return engine::stg::ReplayDate{.year = 1970, .month = 1, .weekday = 4, .day = 1}; });
  }

  api.list.emplace([](std::string const& path) {
    std::vector<std::string> names;
    if (auto entries = engine::io::list_directory(path)) {
      auto const prefix = path.empty() || path.ends_with('/') || path.ends_with('\\') ? path : path + "/";
      for (auto const& entry: *entries)
        if (entry.is_regular_file) names.push_back(prefix + entry.name);
    }
    return names;
  });
  connect_assets();
  connect_preload();
}

auto Application::finish() -> void {
  running = false;
  journal.write("Finalizing application.");
  files.wait();
  files.shutdown();
  core.quiesce();
  flush_manifest();
  while (core.step() > Step::application) {
    switch (release_step(core)) {
    case Step::system:
      system.reset();
      clear_menu();
      break;
    case Step::tasks: break;
    case Step::input: bindings.clear(); break;
    case Step::sound:
      if (sounds && !sounds->clear()) warn("Audio stop failed.");
      if (lifetime) {
        std::vector<engine::audio::VoiceActivity> activity;
        core.context.audio.read_activity(activity);
        output(std::format("audio_shutdown live={}\n", ranges::count_if(activity, [](auto const& v) {
          return v.generation != 0;
        })));
      }
      sounds.reset();
      break;
    case Step::text:
      glyphs.clear();
      layout_faces.clear();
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
      journal.write("DirectGraphics: Finalizing.");
      graphics.reset_targets();
      journal.write("DirectGraphics: Finalized.");
      break;
    case Step::timing:
    case Step::files : break;
    default          : std::terminate();
    }
  }
  journal.window = nullptr;
  journal.write("Application finalized.");
}
