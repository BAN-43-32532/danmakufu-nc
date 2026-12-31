module dnc.app;
import std;
import dnc.engine.platform.target;
import dnc.engine.graphics.backend;
import dnc.engine.core.directory;
import dnc.engine.platform.desktop;
import dnc.app.diagnostic;
import dnc.engine.stg.game;
import dnc.engine.script.vm;
import dnc.engine.session;
import dnc.engine.session.render_session;
import dnc.engine.core.utility;
import dnc.vendor.sdl;
import dnc.engine.core.type;
import dnc.engine.platform;
import dnc.engine.platform.config_ui;
import dnc.engine.platform.update;

namespace fs     = std::filesystem;
namespace ranges = std::ranges;
namespace views  = std::views;

namespace {
using graphics_backends = gfx::Backends;
std::string codepage;
using engine::session::Step;

auto apply_window_theme(auto& core, std::string_view preference) -> void {
  auto mode = engine::config_ui::resolve_theme(SDL_GetSystemTheme(), engine::platform::high_contrast(), preference);
  engine::platform::title_bar(core.window.sdl_window(), mode != engine::config_ui::ThemeMode::light);
  core.overlay.set_theme(mode);
}

struct Session {
  std::string                                   theme_preference;
  engine::update::Check                         updates;
  telemetry::Order                              order;
  telemetry::Profile                            profile;
  engine::session::EngineCore                   core;
  engine::script::CompiledScript::Installation  install{core.runtime};
  engine::script::VirtualMachine::RetiredFrames retired;
  std::unique_ptr<Configuration>                settings;
  std::unique_ptr<Application>                  app;
  bool in_slack{}, pending_fullscreen{}, pending_resize{}, pending_display{}, iterating{};

  Session(engine::session::Config snapshot, bool profiling):
    core(std::move(snapshot), {}, profiling ? &profile.native_compiled : nullptr) {
    if (profiling) {
      if (telemetry::enabled("DNC_PROFILE_NO_READAHEAD")) core.runtime.options.queue = nullptr;
      profile.start();
    }
    if (!core.config.headless) engine::script::VirtualMachine::retirement = &retired;
  }

  Session(Session const&)                    = delete;
  Session(Session&&)                         = delete;
  auto operator=(Session const&) -> Session& = delete;
  auto operator=(Session&&) -> Session&      = delete;

  auto resize() -> void {
    auto const& m       = core.metrics;
    bool const  refresh = m.pixel_width && m.pixel_height && std::exchange(pending_display, false);
    app->resize(static_cast<unsigned>(m.pixel_width), static_cast<unsigned>(m.pixel_height), m.display_scale, refresh);
  }

  ~Session() { engine::script::VirtualMachine::retirement = nullptr; }
};

auto configure(Configuration const& config, engine::config::Options const& options) -> engine::platform::WindowConfig {
  auto title = config.get_window_title();
  if (title.empty()) title = engine::platform::default_error_title();
  auto        w            = config.get_screen_width();
  auto        h            = config.get_screen_height();
  auto const& custom_sizes = config.window_size_list();
  auto const  size_index   = config.get_window_size();
  auto const  fallback     = !custom_sizes.empty() && size_index >= 0 && std::cmp_less(size_index, custom_sizes.size())
                             ? custom_sizes[static_cast<std::size_t>(size_index)]
                             : engine::presentation::resolve_window_extent({w, h, size_index});
  auto const  extent       = engine::presentation::parse_window_size(options.at("window_size")).value_or(fallback);
  std::vector<engine::platform::ClientBounds> bounds_list;
  bounds_list.reserve(custom_sizes.size());
  for (auto const size: custom_sizes) bounds_list.push_back({size.width, size.height});
  return {
    .title          = title,
    .width          = extent.width,
    .height         = extent.height,
    .fullscreen     = config.get_screen_mode() == 0,
    .logical_width  = w,
    .logical_height = h,
    .custom_sizes   = std::move(bounds_list)
  };
}

std::unique_ptr<Session> active_session;

auto stopped_result(Application const& app) noexcept -> SDL_AppResult {
  return (engine::target::browser || app.headless || app.sampling) && app.exit_code ? SDL_APP_FAILURE : SDL_APP_SUCCESS;
}

auto initialize(void** state, std::span<std::string_view const> arguments) -> SDL_AppResult {
  std::vector<std::string_view> args;
  if (!arguments.empty()) args.push_back(arguments.front());
  auto const startup        = engine::platform::startup_arguments(arguments);
  bool const allow_multiple = startup.allow_multiple;
  codepage                  = {};
  for (auto arg: startup.options) {
    auto const split = arg.find('=');
    auto const key   = arg.substr(0, split);
    if (key != "--codepage" && key != "--script-codepage" && key != "--script_codepage") {
      args.push_back(arg);
      continue;
    }
    if (split == arg.npos || !engine::config::valid("script_codepage", arg.substr(split + 1))) return SDL_APP_FAILURE;
    codepage = arg.substr(split + 1);
  }
  journal.suppress_dialog = (args.size() > 1 && args[1] == "--precompile")
                         || ranges::contains(args, std::string_view{"--headless"})
                         || ranges::contains(args, std::string_view{"--frame-samples"});
  bool profile = false, sampling = false, loading_bench{};
  int  pulse      = 0;
  auto jit        = engine::script::Jit::async;
  bool disk_cache = true;
  if (args.size() > 1 && args[1] == "--precompile") {
    if (args.size() < 3) return SDL_APP_FAILURE;
    PrecompileOptions compile{.codepage = codepage};
    bool              simd_seen{};
    for (auto const option: std::span(args).subspan(3)) {
      if (option == "--progress" && !compile.progress) compile.progress = true;
      else if (option.starts_with("--game-mode=") && compile.game_mode.empty()) {
        compile.game_mode = option.substr(option.find('=') + 1);
        if (!engine::config::valid("game_mode", compile.game_mode)) return SDL_APP_FAILURE;
      } else if (option.starts_with("--legacy-multiline-string-line-offset=") && compile.multiline.empty()) {
        compile.multiline = option.substr(option.find('=') + 1);
        if (!engine::config::valid("legacy_multiline_string_line_offset", compile.multiline)) return SDL_APP_FAILURE;
      } else if ((option == "--simd=avx2" || option == "--simd=auto") && !simd_seen) {
        compile.both = option == "--simd=avx2" || engine::simd::capabilities().avx2;
        simd_seen    = true;
      } else return SDL_APP_FAILURE;
    }
    auto const ok = precompile(args[2], compile);
    return ok ? SDL_APP_SUCCESS : SDL_APP_FAILURE;
  }
  bool                    headless = false, warp = false, dump_layers = false;
  auto                    motion_probe = Application::MotionProbe::off;
  int                     warp_from{}, warp_scale{1}, stage_seed{};
  bool                    sample_only{}, hold_shot{}, through_stages{};
  std::map<int, int>      captures, stage_captures;
  std::string             dump;
  engine::simd::Plan      plan;
  engine::config::Options options;
  bool                    strict = false;
  if (auto env = telemetry::environment("DNC_BACKEND"); !env.empty()) {
    options["backend"] = env;
    strict             = true;
  }
  std::optional<engine::script::RngMode> replay_rng;
  bool                                   live_stage = false, menu_only = false, invincible = false;
  std::vector<int>                       checkpoints;
  int                                    limit = 0, stage_limit = 0;
  std::map<int, int>                     keys, stage_keys;
  auto                                   parse_pos_int = [](std::string_view text, int& out) -> bool {
    while (!text.empty() && (text.front() == ' ' || (text.front() >= 9 && text.front() <= 13))) text.remove_prefix(1);
    if (text.starts_with('+')) text.remove_prefix(1);
    if (text.empty()) return false;
    auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), out);
    return ec == std::errc{} && end == text.data() + text.size() && out > 0 && out < std::numeric_limits<int>::max();
  };
  for (std::size_t i = 1; i < args.size(); ++i) {
    std::string_view arg = args[i];
    if (arg == "--headless") headless = true;
    else if (arg == "--no-script-cache") disk_cache = false;
    else if (arg == "--jit=off") jit = engine::script::Jit::off;
    else if (arg == "--jit=eager") jit = engine::script::Jit::eager;
    else if (arg == "--jit=sync") jit = engine::script::Jit::sync;
    else if (arg == "--jit=async") jit = engine::script::Jit::async;
    else if (arg.starts_with("--jit=")) return SDL_APP_FAILURE;
    else if (arg == "--profile") profile = true;
    else if (arg == "--frame-samples") sampling = profile = true;
    else if (arg == "--loading-bench") loading_bench = sampling = true;
    else if (arg.starts_with("--simd=")) {
      if (!plan.select(arg.substr(7))) {
        engine::io::diagnostic(std::format("Unsupported SIMD tier: {}\n", arg.substr(7)));
        return SDL_APP_FAILURE;
      }
    } else if (arg.starts_with("--replay-rng=")) {
      if (arg == "--replay-rng=ph3") replay_rng = engine::script::RngMode::ph3_mt_u32;
      else if (arg == "--replay-rng=woo") replay_rng = engine::script::RngMode::woo_std_uniform;
      else if (arg == "--replay-rng=default") replay_rng.reset();
      else return SDL_APP_FAILURE;
    } else if (arg == "--live-stage") live_stage = true;
    else if (arg == "--invincible") invincible = true;
    else if (arg == "--menu-only") menu_only = true;
    else if (arg == "--motion-probe=repeat") motion_probe = Application::MotionProbe::repeat;
    else if (arg == "--motion-probe=smooth") motion_probe = Application::MotionProbe::smooth;
    else if (arg == "--warp-render") warp = true;
    else if (arg == "--sample-only") sample_only = true;
    else if (arg == "--through-stages") through_stages = true;
    else if (arg == "--hold-shot") hold_shot = true;
    else if (
      arg == "--pulse-frame"
      || arg == "--stage-seed"
      || arg == "--capture-frame"
      || arg == "--capture-stage"
      || arg == "--warp-scale"
    ) {
      int n{};
      if (++i >= args.size() || !parse_pos_int(args[i], n)) return SDL_APP_FAILURE;
      if (arg == "--pulse-frame") pulse = n;
      else if (arg == "--stage-seed") stage_seed = n;
      else if (arg == "--warp-scale") {
        if (n > 3) return SDL_APP_FAILURE;
        warp_scale = n;
      } else (arg == "--capture-frame" ? captures : stage_captures).emplace(n, n);
    } else if (arg == "--dump-layers") dump_layers = true;
    else if (arg == "--dump-frame") {
      if (++i >= args.size()) return SDL_APP_FAILURE;
      auto const parsed = engine::text::from_utf8(args[i]);
      if (!parsed) return SDL_APP_FAILURE;
      dump = args[i];
    } else if (arg.starts_with("--") && arg.contains('=')) {
      auto       split = arg.find('=');
      auto       key   = std::string{arg.substr(2, split - 2)};
      auto const val   = arg.substr(split + 1);
      ranges::replace(key, '-', '_');
      if (key == "audio_rate") key = "audio_sample_rate";
      if (key == "stage_clear") {
        if (val != "priority" && val != "enter") return SDL_APP_FAILURE;
      } else if (key == "backend") strict = true;
      else if (engine::config::is_flag(key) && key != "high_refresh" && key != "dynamic_frame_delay") {
        if (!engine::text::parse_bool_flag(val)) return SDL_APP_FAILURE;
      } else if (!engine::config::valid(key, val)) return SDL_APP_FAILURE;
      options[std::move(key)] = val;
    } else if (arg == "--frames" || arg == "--stage-frames" || arg == "--checkpoint" || arg == "--warp-from") {
      int n{};
      if (++i >= args.size() || !parse_pos_int(args[i], n)) return SDL_APP_FAILURE;
      if (arg == "--checkpoint") {
        checkpoints.push_back(n);
        continue;
      }
      (arg == "--warp-from" ? warp_from : arg == "--frames" ? limit : stage_limit) = n;
    } else if (arg == "--keys" || arg == "--stage-keys") {
      auto& route = arg == "--keys" ? keys : stage_keys;
      if (++i >= args.size()) return SDL_APP_FAILURE;
      std::map<std::string, int> const ids{
        {  "SHOT",   game::Services::KEY_SHOT},
        {  "BOMB",   game::Services::KEY_BOMB},
        {    "UP",     game::Services::KEY_UP},
        {  "DOWN",   game::Services::KEY_DOWN},
        {  "LEFT",   game::Services::KEY_LEFT},
        { "RIGHT",  game::Services::KEY_RIGHT},
        {    "OK",     game::Services::KEY_OK},
        {"CANCEL", game::Services::KEY_CANCEL}
      };
      auto const bytes = engine::vfs::read_file_bytes(args[i]);
      if (!bytes) return SDL_APP_FAILURE;
      auto const tokens = engine::text::parse_timed_tokens(
        std::string(std::from_range, *bytes | views::transform([](auto x) { return static_cast<char>(x); }))
      );
      if (!tokens || tokens->empty()) return SDL_APP_FAILURE;
      for (auto const& [frame, key]: *tokens) {
        if (frame <= 0 || !ids.contains(key) || !route.emplace(frame, ids.at(key)).second) return SDL_APP_FAILURE;
      }
    } else if (arg.starts_with("--") && arg != "--no-update") return SDL_APP_FAILURE;
  }
  if (motion_probe != Application::MotionProbe::off && (!warp || !headless)) return SDL_APP_FAILURE;
  if ((!warp && !dump.empty()) || (!headless && (warp || (!sampling && (!keys.empty() || stage_limit)))))
    return SDL_APP_FAILURE;
  if (loading_bench && (headless || ranges::contains(args, std::string_view{"--frame-samples"})))
    return SDL_APP_FAILURE;
  if ((sampling && keys.empty()) || (pulse && !sampling)) return SDL_APP_FAILURE;
  if (through_stages && (!headless || !stage_limit)) return SDL_APP_FAILURE;
  if (invincible && (!headless || !live_stage)) return SDL_APP_FAILURE;
  if (!stage_keys.empty() && !live_stage) return SDL_APP_FAILURE;
  if (live_stage && ((!headless && !sampling) || !stage_limit)) return SDL_APP_FAILURE;
  if (menu_only && (!headless || keys.empty() || stage_limit)) return SDL_APP_FAILURE;
  if (!keys.empty() && !stage_limit && !menu_only) stage_limit = 2000;
  if ((warp_from || dump_layers) && (!warp || !stage_limit || warp_from > stage_limit || (dump_layers && dump.empty())))
    return SDL_APP_FAILURE;
  if ((sample_only || !captures.empty() || !stage_captures.empty()) && (!warp || dump.empty())) return SDL_APP_FAILURE;
  if (
    ((hold_shot || stage_seed) && !live_stage)
    || (warp_scale != 1 && !warp)
    || (!stage_captures.empty() && !stage_limit)
  )
    return SDL_APP_FAILURE;
  engine::platform::SingleInstance instance;
  auto const                       root = PathProperty::module_directory();
  if (!headless && !allow_multiple && !instance.acquire("dnc", root)) {
    [[maybe_unused]] auto const ignored = instance.activate_existing();
    return SDL_APP_SUCCESS;
  }
  if (!headless) { [[maybe_unused]] auto const ignored = engine::jobs::apply_performance_qos(); }
  auto  settings = std::make_unique<Configuration>(PathProperty::module_directory(), codepage);
  auto* config   = settings.get();
  for (auto const& [key, setting]: config->graphics) options.try_emplace(key, setting);

  auto const requested = engine::presentation::parse_game_mode(options.at("game_mode"));
  config->apply_screen_mode(requested);
  auto request     = engine::presentation::make_backend_request(options, {strict, warp});
  auto wc          = configure(*config, options);
  wc.disable_ime   = engine::presentation::option_flag(options, "disable_ime", true);
  auto const flags = graphics_backends::window_flags(request.name);
  bool const known = flags.has_value();
  wc.flags         = flags.value_or(0);
  if (!known && strict) {
    engine::io::diagnostic(std::format("Unknown backend: {}\n", request.name.c_str()));
    return SDL_APP_FAILURE;
  }
  engine::session::Config snapshot{
    headless, sampling || engine::presentation::option_flag(options, "mute"), plan, jit, {}, {}, {}, {}
  };
  snapshot.window             = wc;
  snapshot.logic_fps          = engine::presentation::parse_logic_fps(options.at("logic_fps"));
  auto const fps              = engine::presentation::parse_game_fps(options.at("game_fps"));
  snapshot.game_fps           = fps ? fps : engine::presentation::default_game_fps;
  snapshot.output_sample_rate = engine::presentation::parse_audio_sample_rate(options.at("audio_sample_rate"));
  snapshot.follow_speed       = options.at("audio_speed") == "follow";

  if (disk_cache) snapshot.scripts = root + engine::io::utf8_path(engine::io::script_cache);
  if (auto dir = telemetry::environment("DNC_SHADER_CACHE"); !dir.empty()) {
    if (dir != "off") snapshot.shaders = dir;
  } else if (!headless) snapshot.shaders = root + engine::io::utf8_path(engine::io::shader_cache);
  snapshot.backend       = std::move(request);
  snapshot.sprite_filter = engine::presentation::make_sprite_filter(options);
  snapshot.present       = engine::presentation::make_present_config(options);
  active_session         = std::make_unique<Session>(std::move(snapshot), profile);
  auto* session          = active_session.get();
  *state                 = session;
  session->settings      = std::move(settings);
  auto& core             = session->core;
  auto  opened           = core.open_window(strict);
  if (!opened) return SDL_APP_FAILURE;
  bool const window_fallback = *opened;
  if (!claim(core, Step::window)) return SDL_APP_FAILURE;

  if (!claim(core, Step::logger)) return SDL_APP_FAILURE;
  journal.active_log_path.clear();
  journal.sink = &core.context.log;
  if (headless || sampling || config->is_log_file()) {
    auto            path = engine::platform::desktop::log_file(root, PathProperty::module_name());
    std::error_code ec;
    fs::remove(engine::io::extended_path(engine::io::native_path(path)), ec);
    fs::remove(engine::io::extended_path(engine::io::native_path(path + "_")), ec);
    if (!journal.sink->open(path, 10 * 1024 * 1024)) engine::io::diagnostic("Cannot open log file\n");
    else journal.active_log_path = std::move(path);
  }
  auto version = engine::log::fingerprint(DNC_ENGINE_VERSION, DNC_GIT_COMMIT, DNC_BUILD_CONFIG);
  if (!headless) {
    session->theme_preference = options.at("ui_theme");
    apply_window_theme(core, session->theme_preference);
  }
  if (!headless)
    core.overlay.attach(
      core.context.log, version, config->is_log_window(), !config->is_mouse_visible(), core.window.sdl_window()
    );
  auto const effective_mode = engine::script::effective_game_mode(requested, config->detected_engine());
  engine::overlay::startup(
    core.context.log,
    version,
    {wc.fullscreen,
     config->get_screen_width(),
     config->get_screen_height(),
     wc.width,
     wc.height,
     config->get_fps_type(),
     config->is_log_window(),
     config->is_log_file(),
     config->is_mouse_visible(),
     config->get_pad_index(),
     config->get_package_script_path(),
     root,
     core.config.mute,
     headless,
     warp,
     codepage,
     effective_mode},
    options
  );
  session->app              = std::make_unique<Application>(core, *config);
  auto* app                 = session->app.get();
  app->default_window_title = wc.title;
  if (instance.locked()) {
    app->instance_directory = root;
    app->instance           = std::move(instance);
  }

  if (!claim(core, Step::application)) return SDL_APP_FAILURE;
  auto effective = core.config.backend;
  if (window_fallback || !known) {
    engine::io::diagnostic(
      window_fallback ? std::format("Configured backend {} window unavailable, falling back to auto\n", effective.name)
                      : std::format("Unknown configured backend: {}, falling back to auto\n", effective.name)
    );
    journal.write(
      window_fallback ? "Configured backend window unavailable, falling back to auto"
                      : "Unknown configured backend, falling back to auto",
      Level::warn
    );
    effective.name = "auto";
  }

  if (auto clear = options.find("stage_clear"); clear != options.end() && clear->second == "enter") {
    app->api.stage_clear = game::StageClear::enter;
    journal.write("Stage clear on entry enabled.");
  }
  app->backend_request            = std::move(effective);
  app->headless                   = headless;
  app->sampling                   = sampling;
  app->loading_bench              = loading_bench;
  app->pause_on_blur              = engine::presentation::option_flag(options, "pause_on_blur", true);
  app->skip_key_enabled           = engine::presentation::option_flag(options, "skip_key", true);
  app->timing.dynamic_frame_delay = engine::presentation::option_flag(options, "dynamic_frame_delay", true);
  app->experience                 = options.at("high_refresh_mode") == "experience";
  journal.write(
    std::format(
      "dynamic_frame_delay={:d} high_refresh_mode={}", app->timing.dynamic_frame_delay, options.at("high_refresh_mode")
    )
  );
  app->socd_last_input = engine::presentation::option_flag(options, "socd_last_input", false);
  app->pulse           = pulse;
  app->motion_probe    = motion_probe;
  app->warp            = warp;
  app->dump            = std::move(dump);
  app->warp_from       = warp_from;
  app->warp_scale      = warp_scale;
  app->sample_only     = sample_only;
  app->hold_shot       = hold_shot;
  app->through_stages  = through_stages;
  app->stage_seed      = stage_seed;
  app->game_mode       = effective_mode;
  app->dialect         = engine::script::resolve_dialect(
    requested, config->detected_engine(), options.at("legacy_multiline_string_line_offset")
  );
  app->replay_rng     = replay_rng;
  app->captures       = std::move(captures);
  app->stage_captures = std::move(stage_captures);
  app->dump_layers    = dump_layers;
  app->sprite_filter  = core.config.sprite_filter;
  app->present        = core.config.present;
  app->live_stage     = live_stage;
  app->invincible     = invincible;
  app->checkpoints    = std::move(checkpoints);
  app->stage_limit    = stage_limit;
  app->frame_limit    = limit ? limit : stage_limit ? 3000 : 300;
  app->keys           = std::move(keys);
  app->stage_keys     = std::move(stage_keys);
  app->started        = engine::platform::desktop::ticks();
  auto window         = session->core.window.sdl_window();
  if (window) {
    if (!config->is_mouse_visible() && !core.overlay.visible()) SDL_HideCursor();
    session->core.metrics = session->core.window.metrics();
    auto const& info      = session->core.metrics;
    journal.write(
      std::format(
        "SDL window={}x{} pixels={}x{} logical={}x{} refresh={:.3f} Hz ratio={:.3f}",
        info.width,
        info.height,
        info.pixel_width,
        info.pixel_height,
        config->get_screen_width(),
        config->get_screen_height(),
        info.rate.hz,
        info.rate.ticks_ratio
      )
    );
  }
  if (window) app->initial_dpi = session->core.metrics.display_scale;
  if (!app->start(window)) {
    journal.report("Application initialization failed");
    return SDL_APP_FAILURE;
  }
  if (!app->running) return stopped_result(*app);
  if (window && !session->core.window.show()) {
    journal.report("Cannot show the game window");
    return SDL_APP_FAILURE;
  }
  if (window && app->instance.locked()) app->instance.publish_window(window);
  if (window) session->updates.begin(args, config->graphics, [config] { return config->save_config_file(true); });
  return SDL_APP_CONTINUE;
}

auto report_failure(std::string_view message) -> SDL_AppResult {
  engine::io::diagnostic(std::format("executor: {}\n", message));
  journal.write(std::string{message}, Level::error);
  auto const path = journal.dialog_log_path();
  engine::platform::show_error_dialog(
    {.heading  = "The game stopped unexpectedly",
     .summary  = message,
     .log_path = path,
     .headless = journal.suppress_dialog}
  );
  return SDL_APP_FAILURE;
}

template<class action>
auto guarded(action fn) -> SDL_AppResult {
  auto result  = fn();
  auto message = journal.take();
  if (!message.empty()) {
    if (active_session && active_session->app) active_session->app->instance.release();
    return report_failure(message);
  }
  return result;
}
}  // namespace

auto executor::init(void** state, std::span<std::string_view const> arguments) -> SDL_AppResult {
  return guarded([&] { return initialize(state, arguments); });
}

auto executor::event(void* state, SDL_Event* event) -> SDL_AppResult {
  return guarded([&] {
    if (!state || !event) return SDL_APP_CONTINUE;
    auto&      session = *static_cast<Session*>(state);
    auto*      app     = session.app.get();
    bool const focus_change =
      event->type == SDL_EVENT_WINDOW_FOCUS_LOST || event->type == SDL_EVENT_WINDOW_FOCUS_GAINED;
    if (focus_change) {
      auto* window = SDL_GetWindowFromID(event->window.windowID);
      if (!window || window != session.core.window.sdl_window()) return SDL_APP_CONTINUE;
    }
    if (event->type == SDL_EVENT_QUIT || event->type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) return SDL_APP_SUCCESS;
    if (!app || app->headless) return SDL_APP_CONTINUE;
    auto* fps = &app->timing;
    if (
      event->type == SDL_EVENT_KEY_DOWN
      || event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN
      || event->type == SDL_EVENT_MOUSE_BUTTON_DOWN
      || event->type == SDL_EVENT_JOYSTICK_BUTTON_DOWN
    )
      app->initial_screen = false;
    if (event->type == SDL_EVENT_KEY_DOWN) {
      auto const key = event->key.scancode;
      if (
        key == SDL_SCANCODE_F12
        && app->game_mode != engine::presentation::GameMode::ph3sx_130
        && app->game_mode != engine::presentation::GameMode::ph3sx
        && app->game_mode != engine::presentation::GameMode::zlabel
      )
        return event->key.repeat ? SDL_APP_CONTINUE : SDL_APP_SUCCESS;
      if (key == SDL_SCANCODE_PRINTSCREEN) {
        if (!event->key.repeat) app->screenshot = true;
        return SDL_APP_CONTINUE;
      }
      if ((key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_KP_ENTER) && (event->key.mod & sdl::kmod_alt)) {
        if (!event->key.repeat) {
          session.core.input.clear_key(SDL_SCANCODE_LALT);
          session.core.input.clear_key(SDL_SCANCODE_RALT);
          if (session.in_slack) session.pending_fullscreen = true;
          else if (!session.core.window.toggle_fullscreen()) SDL_Log("Fullscreen change failed: %s", SDL_GetError());
          fps->reset();
        }
        return SDL_APP_CONTINUE;
      }
    }
    bool const mode_change = event->type == SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED
                          && event->display.displayID == session.core.window.display_id();
    if (mode_change) session.core.metrics = session.core.window.metrics();
    if (mode_change || session.core.window.refresh_metrics(*event, session.core.metrics)) {
      session.pending_display |= app->present.hdr.mode != gfx::hdr_mode::off
                              && (mode_change
                                  || event->type == SDL_EVENT_WINDOW_DISPLAY_CHANGED
                                  || event->type == SDL_EVENT_WINDOW_HDR_STATE_CHANGED);
      if (session.in_slack) session.pending_resize = true;
      else session.resize();
      fps->reset();
    }
    if (event->type == SDL_EVENT_SYSTEM_THEME_CHANGED) apply_window_theme(session.core, session.theme_preference);
    if (!session.core.overlay.event(*event)) session.core.input.consume(*event, session.core.pads);
    if (focus_change) {
      session.core.window.set_ime_focus(event->type == SDL_EVENT_WINDOW_FOCUS_GAINED);
      if (!app->pause_on_blur || app->sampling) app->resume_timing();
    }
    if (event->type == SDL_EVENT_KEY_DOWN && event->key.scancode == SDL_SCANCODE_F3)
      session.core.window.set_ime_text_input(session.core.overlay.wants_text_input());
    return SDL_APP_CONTINUE;
  });
}

auto executor::iterate(void* state) -> SDL_AppResult {
  if (!state || !static_cast<Session*>(state)->app) return SDL_APP_FAILURE;
  auto& active = static_cast<Session*>(state)->iterating;
  // The SDL live-resize timer can interrupt a frame during event pumping.
  if (std::exchange(active, true)) return SDL_APP_CONTINUE;

  struct FrameGuard {
    bool& running;

    ~FrameGuard() { running = false; }
  } guard{active};

  auto& host = *static_cast<Session*>(state);
  auto& core = host.core;
  auto* app  = host.app.get();
  return guarded([&] {
    if (!app->running) return stopped_result(*app);
    if (!app->headless) {
      auto* fps            = &app->timing;
      auto  pause_for_blur = [&] {
        // Wayland maps a window and grants focus only after the first buffer commit.
        if (app->sampling || !app->graphics.frames) return false;
        bool const pause = app->pause_on_blur && !engine::platform::desktop::foreground(app->main_window);
        if (pause != app->blur_paused) {
          core.context.audio.set_suspended(pause);
          app->blur_paused = pause;
          app->resume_timing();
        }
        if (pause) SDL_Delay(10);
        return pause;
      };
      if (pause_for_blur()) return SDL_APP_CONTINUE;
      if (!fps->dynamic_frame_delay) app->freeze_input();
      auto release = [&] { app->instance.release(); };
      auto recover = [&] {
        if (!app->instance_directory.empty() && app->instance.acquire("dnc", app->instance_directory))
          app->instance.publish_window(app->main_window);
      };
      if (
        host.updates.poll(
          app->main_window, app->initial_screen, {.before_restart = release, .after_restart_failure = recover}
        )
      )
        return SDL_APP_SUCCESS;
      SDL_AppResult result = SDL_APP_CONTINUE;
      SDL_Event     event{};
      auto*         meter   = app->sampling ? telemetry::Profile::get() : nullptr;
      auto          stamp   = [&] { return meter ? meter->sample() : std::int64_t{}; };
      auto          slot    = stamp();
      auto*         gfx     = app;
      auto&         session = gfx->graphics;
      app->sync_display_hz  = app->backend_request.vsync ? core.metrics.rate.hz : 0;
      if (
        !core.pacer.split()
        && !core.pacer.present_throttled(
          {app->sync_display_hz, fps->fast ? fps->fast_hz() : fps->effective_logic_hz(), fps->fast}
        )
      )
        session.wait_for_slot();
      auto         drain  = stamp();
      auto&        frames = host.retired;
      auto         wait   = stamp();
      std::int64_t maintenance{};
      {
        host.in_slack = true;
        session.begin_slack();
        if (app->loading_bench && !app->keys.empty() && app->frames < app->keys.rbegin()->first - 2)
          app->resume_timing();
        else
          fps->wait([&](std::uint64_t remaining) {
            if (
              fps->dynamic_frame_delay
              && !app->input_frozen
              && std::chrono::nanoseconds{core.pacer.now_ns()} >= app->sample_time
            )
              app->freeze_input();
            auto start    = stamp();
            bool progress = session.slack_step(remaining) || frames.drain_one();
            maintenance  += stamp() - start;
            if (progress) return true;
            if (SDL_PollEvent(&event)) {
              start        = stamp();
              result       = executor::event(state, &event);
              maintenance += stamp() - start;
            } else SDL_DelayNS(ranges::min(remaining, std::uint64_t{1'000'000}));
            return result == SDL_APP_CONTINUE;
          });
      }
      auto events = stamp();
      while (result == SDL_APP_CONTINUE && SDL_PollEvent(&event)) result = executor::event(state, &event);
      host.in_slack = false;
      if (meter) {
        meter->slot_ticks  = drain - slot;
        meter->wait_ticks  = events - wait - maintenance;
        meter->drain_ticks = wait - drain + stamp() - events + maintenance;
      }
      if (result != SDL_APP_CONTINUE) return result;
      if (std::exchange(host.pending_fullscreen, false)) {
        if (!core.window.toggle_fullscreen()) SDL_Log("Fullscreen change failed: %s", SDL_GetError());
        fps->reset();
      }
      if (std::exchange(host.pending_resize, false)) {
        host.resize();
        fps->reset();
      }
      if (pause_for_blur()) return SDL_APP_CONTINUE;
      // Slack callbacks stop before the final sleep. A slot can cross sample_time during that sleep.
      if (
        fps->dynamic_frame_delay
        && !app->input_frozen
        && std::chrono::nanoseconds{core.pacer.now_ns()} >= app->sample_time
      )
        app->freeze_input();
    }
    auto const running = app->iterate();
    if (!app->headless) core.window.set_ime_text_input(core.overlay.wants_text_input());
    if (running) return SDL_APP_CONTINUE;
    return stopped_result(*app);
  });
}

auto executor::quit(void* state) -> void {
  if (!state) return;
  auto session = std::move(active_session);
  if (!session) return;
  if (auto* app = session->app.get()) {
    if (app->headless && !app->frames)
      output("headless frames=0 scene=-1 package_objects=0 script_threads=0 state=startup_failed\n");
    app->instance.release();
    guarded([&] {
      app->finish();
      return SDL_APP_SUCCESS;
    });
  }
  auto& core = session->core;
  core.quiesce();
  session->profile.report();
  while (core.step() != Step::empty) {
    switch (release_step(core)) {
    case Step::application: session->app.reset(); break;
    case Step::logger:
      journal.active_log_path.clear();
      journal.sink = nullptr;
      break;
    case Step::window: break;  // RAII, after all consumers and before context.log
    default          : std::terminate();
    }
  }
  journal.sink = nullptr;
}
