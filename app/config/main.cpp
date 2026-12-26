import std;
import dnc.vendor.sdl;
import dnc.vendor.imgui;
import dnc.engine.core.type;
import dnc.engine.core.vfs;
import dnc.engine.platform;
import dnc.engine.graphics.imgui_host;
import dnc.engine.core.config;
import dnc.config.cache;
import dnc.engine.platform.process;
import dnc.config.view;
import dnc.engine.platform.config_text;
import dnc.engine.session.presentation;
import dnc.engine.platform.update;
import dnc.config.cli;

static_assert(sizeof(void*) == 8);
static_assert(SDL_SYSTEM_THEME_DARK == engine::config_ui::system_dark);

namespace desktop {
namespace {
namespace gfx  = engine::graphics;
using Backends = gfx::BackendList<gfx::D3d12Backend, gfx::D3d11Backend, gfx::VulkanBackend>;

auto open_link(Action action) -> bool {
  constexpr std::string_view project  = "https://lenen.vip/dnc";
  constexpr std::string_view releases = "https://github.com/BAN-43-32532/danmakufu-nc/releases/latest";
  if (action == Action::download) return SDL_OpenURL(project.data());
  if (action == Action::releases) return SDL_OpenURL(releases.data());
  return false;
}

auto window_scale(SDL_Window* window) -> float { return std::max(1.f, SDL_GetWindowDisplayScale(window)); }

auto size_window(SDL_Window* window, float dpi, bool initial) -> bool {
  auto const density = SDL_GetWindowPixelDensity(window);
  auto const ratio   = dpi / (density > 0 ? density : 1.f);
  int        max_w = std::numeric_limits<int>::max(), max_h = std::numeric_limits<int>::max();
  SDL_Rect   usable{};
  if (auto display = SDL_GetDisplayForWindow(window); display && SDL_GetDisplayUsableBounds(display, &usable)) {
    int top{}, left{}, bottom{}, right{};
    SDL_GetWindowBordersSize(window, &top, &left, &bottom, &right);
    max_w = std::max(1, usable.w - left - right);
    max_h = std::max(1, usable.h - top - bottom);
  }
  auto const min_w = std::clamp(static_cast<int>(880 * ratio), 1, max_w);
  auto const min_h = std::clamp(static_cast<int>(640 * ratio), 1, max_h);
  if (!SDL_SetWindowMinimumSize(window, min_w, min_h)) return false;
  int w{}, h{};
  if (!SDL_GetWindowSize(window, &w, &h)) return false;
  auto const target_w = std::clamp(initial ? static_cast<int>(920 * ratio) : w, min_w, max_w);
  auto const target_h = std::clamp(initial ? static_cast<int>(688 * ratio) : h, min_h, max_h);
  return (w == target_w && h == target_h) || SDL_SetWindowSize(window, target_w, target_h);
}

struct Session {
  engine::config::Configuration& cfg;
  engine::platform::SingleInstance& instance;
  std::string                    instance_directory;
  View                           view;
  SDL_Window*                    window;
  engine::presentation::Output   output;
  engine::imgui::Host            host;
  engine::imgui::Stats           stats;
  engine::platform::GamepadHub   hub;
  engine::platform::InputState   input;
  CacheJob                       job;
  engine::update::Check          updates;
  engine::update::ManualCheck    manual_updates;
  model::ThemeMode               mode{};
  int                            width{}, height{};
  bool                           quit{}, focused{}, text_input_active{};
  bool                           restart_lock{};
  std::uint32_t                  current_display{};
  int                            dirty = 2;
  bool                           iterating{};
  SDL_TimerID                    job_timer{};

  ~Session() {
    if (job_timer) SDL_RemoveTimer(job_timer);
    if (text_input_active) SDL_StopTextInput(window);
  }

  static void wake() noexcept {
    SDL_Event event{};
    event.type = SDL_EVENT_USER;
    SDL_PushEvent(&event);
  }

  // Timer threads only wake SDL. They never borrow the window or ImGui state.
  static auto tick(void*, SDL_TimerID, Uint32 interval) noexcept -> Uint32 {
    wake();
    return interval;
  }

  Session(engine::config::Configuration& config, SDL_Window* target, engine::platform::SingleInstance& lock,
          std::string directory):
    cfg(config),
    instance(lock),
    instance_directory(std::move(directory)),
    view{model::ConfigModel::from_configuration(cfg), engine::config::choices(true), {}},
    window(target) {}

  auto theme() const -> model::ThemeMode {
    std::string_view preference = view.draft.graphics.at("ui_theme");
    if (auto const* setting = SDL_getenv("DNC_CONFIG_THEME"); setting && *setting) preference = setting;
    return model::resolve_theme(SDL_GetSystemTheme(), engine::platform::high_contrast(), preference);
  }

  auto initialize() -> bool {
    if (!window || !SDL_GetWindowSizeInPixels(window, &width, &height) || width <= 0 || height <= 0) return false;
    engine::platform::set_window_icon(window, engine::platform::WindowIcon::config);
    gfx::DeviceConfig device{
      .window = window, .width = static_cast<unsigned>(width), .height = static_cast<unsigned>(height)
    };
    device.prewarm = false;
    device.hdr     = gfx::hdr_mode::automatic;
    device.gpu     = engine::presentation::make_backend_request(view.draft.graphics, {}).gpu;
    auto attempt =
      [&]<class Backend>(std::type_identity<Backend>, gfx::DeviceConfig const& selected) -> engine::status {
      auto renderer = std::make_unique<gfx::Renderer<Backend>>();
      auto status   = renderer->initialize(selected);
      if (status) output.install(std::move(renderer));
      return status;
    };
    auto const& backend = view.draft.graphics.at("backend");
    if (!Backends::start(backend, device, attempt) && (backend == "auto" || !Backends::start("auto", device, attempt)))
      return false;

    // SDL drives live resize from a Win32 modal timer. Waiting inside AppIterate
    // pumps that same timer recursively until the thread runs out of stack.
    if (!SDL_SetHintWithPriority(sdl::hint_main_callback_rate, "waitevent", SDL_HINT_OVERRIDE)) return false;
    gui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    if (hub.initialize()) refresh_pads();
    current_display = SDL_GetDisplayForWindow(window);
    view.display = gfx::query_display_hdr(window);
    update_style();
    return SDL_SetWindowTitle(window, view.title());
  }

  auto update_hooks() -> engine::update::RestartHooks {
    return {
      .context = this,
      .before_restart = [](void* context) {
        auto& session = *static_cast<Session*>(context);
        session.restart_lock = session.instance.locked();
        session.instance.release();
      },
      .after_restart_failure = [](void* context) {
        auto& session = *static_cast<Session*>(context);
        if (session.restart_lock && session.instance.acquire("dnc_config", session.instance_directory))
          session.instance.publish_window(session.window);
      }
    };
  }

  auto save_update_preferences() -> bool {
    cfg.graphics["auto_update"] = view.draft.graphics.at("auto_update");
    cfg.graphics["ignored_update_version"] = view.draft.graphics.at("ignored_update_version");
    return cfg.save_config_file(true);
  }

  auto begin_updates(std::span<std::string_view const> args) -> void {
    updates.begin(args, view.draft.graphics, [&] { return save_update_preferences(); }, [] { wake(); });
    if (engine::update::enabled(args, view.draft.graphics.at("auto_update") == "1"))
      job_timer = SDL_AddTimer(60, tick, nullptr);
  }

  void refresh_pads() {
    view.pads.clear();
    for (std::size_t i = 0; i < std::min<std::size_t>(hub.count(), engine::input::max_pads); ++i)
      view.pads.push_back(hub.name(i).empty() ? std::string{} : std::format("{}  {}", i + 1, hub.name(i)));
  }

  void update_style() {
    mode = theme();
    engine::platform::title_bar(window, mode != model::ThemeMode::light);
    auto const dpi = window_scale(window);
    view.style(mode, dpi);
    size_window(window, dpi, false);
    auto [w, h]         = engine::platform::client_bounds(SDL_GetDisplayForWindow(window));
    view.display_bounds = {w, h};
    view.logical        = {cfg.get_screen_width(), cfg.get_screen_height()};
  }

  void mark_dirty(int frames) { dirty = std::max(dirty, frames); }

  void sync_text_input() {
    bool const want = focused && !view.capture && gui::GetIO().WantTextInput;
    if (want == text_input_active) return;
    if (want ? SDL_StartTextInput(window) : SDL_StopTextInput(window)) text_input_active = want;
  }

  void refresh_display(bool force_resize, bool layout_changed = false) {
    auto        next    = gfx::query_display_hdr(window);
    auto const  display = SDL_GetDisplayForWindow(window);
    auto const& old     = view.display;
    bool const  changed =
      display != current_display || next.display_id != old.display_id || next.hdr_active != old.hdr_active;
    bool const brightness =
      next.sdr_white_nits != old.sdr_white_nits || next.max_nits != old.max_nits || next.min_nits != old.min_nits;
    current_display = display;
    view.display    = std::move(next);
    if (force_resize || changed) width = 0;
    if (force_resize || changed || layout_changed || theme() != mode) {
      update_style();
      mark_dirty(2);
    } else if (brightness) mark_dirty(2);
  }

  void command(Action action) {
    if (action == Action::none) return;
    view.error = nullptr;
    switch (action) {
    case Action::start:
    case Action::save:
      view.draft.apply_to(cfg);
      if (!cfg.save_editor()) view.error = &labels::save_error;
      else if (action == Action::start && !engine::platform::process::launch()) view.error = &labels::start_error;
      else quit = true;
      break;
    case Action::cancel : quit = true; break;
    case Action::compile:
    case Action::clear:
      view.busy = job.start(
        action == Action::compile, labels::index(labels::encodings, view.draft.graphics.at("script_codepage")),
        engine::config_text::Report::window, [] { wake(); }
      );
      if (view.busy) job_timer = SDL_AddTimer(60, tick, nullptr);
      else view.error = &labels::cache_error;
      break;
    case Action::cancel_cache:
      job.cancel();
      break;
    case Action::check_update:
      view.checking_update = manual_updates.begin([] { wake(); });
      view.update_status.clear();
      if (view.checking_update && !job_timer) job_timer = SDL_AddTimer(60, tick, nullptr);
      break;
    case Action::calibrate:
      refresh_display(false);
      view.open_calibration = true;
      break;
    case Action::download:
    case Action::releases:
      if (!open_link(action)) view.error = &labels::link_error;
      break;
    default: break;
    }
    mark_dirty(2);
  }

  auto iterate() -> SDL_AppResult {
    if (view.busy) {
      auto const& previous = view.cache_progress;
      auto        current  = job.progress();
      auto fields = [](auto const& p) {
        return std::tie(p.done, p.total, p.scripts, p.shaders, p.fragments, p.errors, p.current_file);
      };
      if (previous.has_value() != current.has_value() || (current && fields(*previous) != fields(*current))) {
        view.cache_progress = std::move(current);
        mark_dirty(1);
      }
    }
    if (job.poll(view.result)) {
      view.busy = false;
      view.cache_progress.reset();
      mark_dirty(2);
    }
    if (manual_updates.state() != engine::update::ManualState::idle) {
      auto result = manual_updates.poll();
      if (result.state != engine::update::ManualState::checking && view.checking_update) {
        view.checking_update = false;
        auto const language = view.language();
        if (result.state == engine::update::ManualState::failed)
          view.update_status = labels::update_check_failed[language];
        else if (result.state == engine::update::ManualState::up_to_date) {
          auto const version = engine::update::current_version();
          view.update_status = std::vformat(labels::up_to_date[language], std::make_format_args(version));
        }
        else if (result.state == engine::update::ManualState::available && manual_updates.execute(
                   window, view.draft.graphics, engine::update::Save([&] { return save_update_preferences(); }),
                   update_hooks()
                 )) quit = true;
        mark_dirty(2);
      }
    }
    if (updates.poll(window, true, update_hooks())) quit = true;
    if (!job.busy() && !view.checking_update && !updates.pending() && job_timer)
      SDL_RemoveTimer(std::exchange(job_timer, 0));
    if (dirty) {
      --dirty;
      if (!draw()) return SDL_APP_FAILURE;
      if (dirty && !quit) wake();
    }
    return quit ? SDL_APP_SUCCESS : SDL_APP_CONTINUE;
  }

  void consume(SDL_Event const& event) {
    switch (event.type) {
    case SDL_EVENT_USER: return;
    case SDL_EVENT_QUIT:
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
      if (!job.busy()) quit = true;
      return;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
      focused = event.type == SDL_EVENT_WINDOW_FOCUS_GAINED;
      if (focused) refresh_display(false);
      else input.reset_live_state();
      host.event(event);
      sync_text_input();
      mark_dirty(1);
      return;
    case SDL_EVENT_WINDOW_MOVED:
      if (SDL_GetDisplayForWindow(window) != current_display) refresh_display(false);
      return;
    case SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED:
    case SDL_EVENT_DISPLAY_USABLE_BOUNDS_CHANGED:
      if (event.display.displayID != current_display) return;
      refresh_display(event.type == SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED, true);
      return;
    case SDL_EVENT_WINDOW_HDR_STATE_CHANGED    :
    case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
    case SDL_EVENT_SYSTEM_THEME_CHANGED        : refresh_display(false); return;
    case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED: refresh_display(false, true); return;
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED   : mark_dirty(2); return;
    case SDL_EVENT_MOUSE_MOTION                :
    case SDL_EVENT_MOUSE_WHEEL                 :
    case SDL_EVENT_WINDOW_EXPOSED              :
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
      host.event(event);
      mark_dirty(1);
      return;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP  :
    case SDL_EVENT_KEY_UP           :
    case SDL_EVENT_TEXT_INPUT       : break;
    case SDL_EVENT_KEY_DOWN:
      if (view.capture && !view.popup_open) {
        if (
          !event.key.repeat
          && view.draft.capture_key(
            *view.capture, engine::platform::scancode_to_dik(static_cast<std::uint16_t>(event.key.scancode))
          )
        )
          view.advance();
        mark_dirty(2);
        return;
      }
      break;
    case SDL_EVENT_GAMEPAD_ADDED:
    case SDL_EVENT_GAMEPAD_REMOVED:
      hub.consume(event, input);
      refresh_pads();
      break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
      hub.consume(event, input);
      input.commit_frame();
      if (!focused || !view.capture || view.popup_open) return;
      for (int i = 0; i < 20; ++i) {
        auto pad = view.draft.pad_index;
        if (
          input.pad_button(static_cast<unsigned>(pad), static_cast<unsigned>(i)) == engine::platform::key_state::push
          && view.draft.capture_pad(*view.capture, pad, i)
        ) {
          view.advance();
          mark_dirty(2);
          break;
        }
      }
      return;
    default: return;
    }
    host.event(event);
    mark_dirty(2);
  }

  auto draw() -> bool {
    int w{}, h{};
    if (!SDL_GetWindowSizeInPixels(window, &w, &h)) return false;
    if (w <= 0 || h <= 0 || (SDL_GetWindowFlags(window) & sdl::window_minimized)) return true;
    if (w != width || h != height) {
      if (!output.visit([&](auto& renderer) {
        return renderer.resize(static_cast<unsigned>(w), static_cast<unsigned>(h));
      }))
        return false;
      width        = w;
      height       = h;
    }
    auto info       = output.visit([](auto& renderer) { return renderer.telemetry(); });
    view.active_hdr = info.active_hdr;
    host.begin({w, h, SDL_GetWindowPixelDensity(window)});
    auto lang      = view.language();
    auto old_theme = view.draft.graphics.at("ui_theme");
    auto action    = view.draw(&output);
    if (view.preview_failed || !host.submit(output, stats, {}, view.ui_nits(), view.encoded) || !output.present())
      return false;
    if (view.language() != lang && !SDL_SetWindowTitle(window, view.title())) return false;
    if (view.draft.graphics.at("ui_theme") != old_theme) {
      update_style();
      mark_dirty(2);
    }
    sync_text_input();
    command(action);
    return true;
  }
};

struct Application {
  explicit Application(std::string root): config(root), instance_directory(std::move(root)) {}

  engine::config::Configuration                             config;
  std::string                                               instance_directory;
  engine::platform::SingleInstance                          instance;
  std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window{nullptr, SDL_DestroyWindow};
  std::optional<Session>                                    session;

  auto start() -> bool {
    SDL_SetHint("SDL_WINDOWS_DPI_AWARENESS", "permonitorv2");
    if (!SDL_Init(sdl::init_video)) return false;
    window.reset(SDL_CreateWindow(
      "Danmakufu: New Classic", 920, 688, sdl::window_hidden | sdl::window_high_pixel_density | sdl::window_resizable
    ));
    if (!window || !size_window(window.get(), window_scale(window.get()), true)) return false;
    SDL_SetWindowPosition(window.get(), sdl::windowpos_centered, sdl::windowpos_centered);
    auto& ui = session.emplace(config, window.get(), instance, instance_directory);
    // Count the hidden first frame towards the same two-frame layout budget.
    if (!ui.initialize() || ui.iterate() != SDL_APP_CONTINUE || !SDL_ShowWindow(window.get())) return false;
    if (instance.locked()) instance.publish_window(ui.window);
    return true;
  }

  auto start(std::span<std::string_view const> args) -> bool {
    if (!start()) return false;
    session->begin_updates(args);
    return true;
  }
};

// SDL borrows the session until AppQuit, including partial initialization failures.
std::optional<Application> application;
}  // namespace
auto init(void** state, std::span<std::string_view const> args) -> SDL_AppResult {
  auto [filtered, allow_multiple] = engine::platform::startup_arguments(args);
  std::vector<std::string_view> startup_args;
  std::vector<std::string_view> cli_args;
  for (auto arg: filtered) {
    if (arg == "--no-update") startup_args.push_back(arg);
    else {
      startup_args.push_back(arg);
      cli_args.push_back(arg);
    }
  }
  auto root = engine::vfs::module_path();
  root.resize(root.find_last_of("/\\") + 1);
  if (root.empty()) return SDL_APP_FAILURE;
  auto& app = desktop::application.emplace(std::move(root));
  if (!cli_args.empty()) {
    int code = desktop::cli(app.config, cli_args);
    if (code == 2) {
      desktop::application.reset();
      engine::platform::process::invalid_arguments();
    }
    return code ? SDL_APP_FAILURE : SDL_APP_SUCCESS;
  }
  if (!allow_multiple && !app.instance.acquire("dnc_config", app.instance_directory)) {
    [[maybe_unused]] auto activated = app.instance.activate_existing();
    desktop::application.reset();
    return SDL_APP_SUCCESS;
  }
  if (!app.start(startup_args)) return SDL_APP_FAILURE;
  *state = &*app.session;
  return SDL_APP_CONTINUE;
}
}  // namespace desktop

extern "C" SDL_AppResult SDL_AppInit(void** state, int argc, char** argv) {
  auto arguments = engine::platform::normalize_arguments(argc, argv);
  return desktop::init(state, arguments);
}

extern "C" SDL_AppResult SDL_AppEvent(void* state, SDL_Event* event) {
  if (!state) return SDL_APP_CONTINUE;
  auto& ui = *static_cast<desktop::Session*>(state);
  ui.consume(*event);
  return ui.quit ? SDL_APP_SUCCESS : SDL_APP_CONTINUE;
}

extern "C" SDL_AppResult SDL_AppIterate(void* state) {
  if (!state) return SDL_APP_CONTINUE;
  auto& ui = *static_cast<desktop::Session*>(state);
  if (std::exchange(ui.iterating, true)) return SDL_APP_CONTINUE;
  auto result  = ui.iterate();
  ui.iterating = false;
  return result;
}

extern "C" void SDL_AppQuit(void*, SDL_AppResult) {
  desktop::application.reset();
}
