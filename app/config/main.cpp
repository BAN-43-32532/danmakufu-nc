#include <cstddef>
#include <imgui.h>
#include <SDL3/SDL.h>
import std;
import dnc.engine.core.types;
import dnc.engine.core.utility;
import dnc.engine.core.log;
import dnc.engine.platform;
import dnc.engine.graphics.imgui_host;
#include "CacheAction.hpp"
#include "platform.hpp"
#include "view.hpp"

static_assert(sizeof(void*) == 8);
static_assert(SDL_SYSTEM_THEME_DARK == engine::config_ui::system_dark);

namespace desktop {
namespace {
namespace gfx  = engine::graphics;
using Backends = gfx::BackendList<gfx::D3d12Backend, gfx::D3d11Backend, gfx::VulkanBackend>;

struct Video {
  bool active = SDL_Init(SDL_INIT_VIDEO);

  ~Video() {
    if (active) SDL_Quit();
  }
};

auto theme() -> model::ThemeMode {
  auto const* setting = SDL_getenv("DNC_CONFIG_THEME");
  return model::resolve_theme(SDL_GetSystemTheme(), high_contrast(), setting ? setting : "auto");
}

auto open_link(Action action) -> bool {
  constexpr std::string_view project  = "https://lenen.vip/dnc";
  constexpr std::string_view releases = "https://github.com/BAN-43-32532/danmakufu-nc/releases/latest";
  if (action == Action::download) return SDL_OpenURL(project.data());
  if (action == Action::releases) return SDL_OpenURL(releases.data());
  return false;
}

struct Session {
  engine::config::Configuration& cfg;
  View                           view;
  SDL_Window*                    window;
  void*                          handle;
  engine::presentation::Output   output;
  engine::imgui::Host            host;
  engine::imgui::Stats           stats;
  engine::platform::GamepadHub   hub;
  engine::platform::InputState   input;
  CacheJob                       job;
  model::ThemeMode               mode{};
  int                            width{}, height{};
  bool                           quit{}, focused{};
  int                            dirty = 2;

  Session(engine::config::Configuration& config, SDL_Window* target):
    cfg(config),
    view{model::ConfigModel::from_configuration(cfg), engine::config::choices(), {}},
    window(target),
    handle(native_handle(target)) {}

  auto initialize() -> bool {
    if (!handle || !SDL_GetWindowSizeInPixels(window, &width, &height) || width <= 0 || height <= 0) return false;
    gfx::DeviceConfig device{
      .native_window = handle, .width = static_cast<unsigned>(width), .height = static_cast<unsigned>(height)
    };
    auto attempt = [&]<class Backend>(std::type_identity<Backend>) -> engine::status {
      auto renderer = std::make_unique<gfx::Renderer<Backend>>();
      auto status   = renderer->initialize(device);
      if (status) output.install(std::move(renderer));
      return status;
    };
    auto backend = view.draft.graphics.at("backend");
    if (
      !Backends::select_and_run(backend, device, attempt, true)
      && (backend == "auto" || !Backends::select_and_run("auto", device, attempt, true))
    ) {
      device.prefer_warp = true;
      if (!Backends::select_and_run("d3d11", device, attempt, true)) return false;
    }
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    if (hub.initialize()) refresh_pads();
    update_style();
    return SDL_SetWindowTitle(window, view.title());
  }

  void refresh_pads() {
    view.pads.clear();
    for (std::size_t i = 0; i < std::min<std::size_t>(hub.count(), engine::input::max_pads); ++i)
      view.pads.push_back(hub.name(i).empty() ? std::string{} : std::format("{}  {}", i + 1, hub.name(i)));
  }

  void update_style() {
    mode = theme();
    title_bar(handle, mode != model::ThemeMode::light);
    float dpi = std::max(1.f, SDL_GetWindowDisplayScale(window));
    view.style(mode, dpi);
    auto ratio = dpi / std::max(1.f, SDL_GetWindowPixelDensity(window));
    SDL_SetWindowMinimumSize(window, static_cast<int>(620 * ratio), static_cast<int>(410 * ratio));
  }

  void command(Action action) {
    if (action == Action::none) return;
    view.error = nullptr;
    switch (action) {
    case Action::start:
    case Action::save:
      view.draft.apply_to(cfg);
      if (!cfg.save_config_file()) view.error = &labels::save_error;
      else if (action == Action::start && !launch()) view.error = &labels::start_error;
      else quit = true;
      break;
    case Action::cancel : quit = true; break;
    case Action::compile:
    case Action::clear:
      view.busy = job.start(
        action == Action::compile, labels::index(labels::encodings, view.draft.graphics.at("script_codepage"))
      );
      if (!view.busy) view.error = &labels::cache_error;
      break;
    case Action::download:
    case Action::releases:
      if (!open_link(action)) view.error = &labels::link_error;
      break;
    default: break;
    }
    dirty = 2;
  }

  void consume(SDL_Event const& event) {
    switch (event.type) {
    case SDL_EVENT_QUIT:
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
      if (!job.busy()) quit = true;
      return;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
      focused = false;
      input.reset_live_state();
      break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED         : focused = true; break;
    case SDL_EVENT_SYSTEM_THEME_CHANGED        :
    case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED: update_style(); break;
    case SDL_EVENT_KEY_DOWN:
      if (view.capture && !view.popup_open) {
        if (
          !event.key.repeat
          && view.draft.capture_key(
            *view.capture, engine::platform::scancode_to_dik(static_cast<std::uint16_t>(event.key.scancode))
          )
        )
          view.advance();
        dirty = 2;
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
          dirty = 2;
          break;
        }
      }
      return;
    default:
      if (event.type >= SDL_EVENT_JOYSTICK_AXIS_MOTION && event.type <= SDL_EVENT_GAMEPAD_STEAM_HANDLE_UPDATED) return;
      break;
    }
    host.event(event);
    dirty = 2;
  }

  auto draw() -> bool {
    int w{}, h{};
    if (!SDL_GetWindowSizeInPixels(window, &w, &h)) return false;
    if (w <= 0 || h <= 0 || (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED)) return true;
    if (w != width || h != height) {
      if (!output.visit([&](auto& renderer) {
        return renderer.resize(static_cast<unsigned>(w), static_cast<unsigned>(h));
      }))
        return false;
      width  = w;
      height = h;
    }
    host.begin({w, h, SDL_GetWindowPixelDensity(window)});
    auto lang   = view.language();
    auto action = view.draw();
    if (!host.submit(output, stats) || !output.present()) return false;
    if (view.language() != lang && !SDL_SetWindowTitle(window, view.title())) return false;
    command(action);
    return true;
  }

  auto loop() -> bool {
    if (!initialize() || !draw() || !SDL_ShowWindow(window)) return false;
    while (!quit) {
      SDL_Event event{};
      if (SDL_WaitEventTimeout(&event, dirty ? 0 : job.busy() ? 60 : 1000)) {
        do {
          consume(event);
          // Preserve separate down/up frames when multiple clicks arrive during a slow present.
          if (
            event.type == SDL_EVENT_MOUSE_BUTTON_DOWN
            || event.type == SDL_EVENT_MOUSE_BUTTON_UP
            || event.type == SDL_EVENT_KEY_DOWN
            || event.type == SDL_EVENT_KEY_UP
          )
            break;
        } while (!quit && SDL_PollEvent(&event));
      } else if (!dirty && !job.busy() && theme() != mode) {
        update_style();
        dirty = 2;
      }
      if (job.poll(view.result)) {
        view.busy = false;
        dirty     = 2;
      }
      if (!quit && dirty) {
        --dirty;
        if (!draw()) return false;
      }
    }
    return true;
  }
};
}  // namespace

auto run(engine::config::Configuration& config) -> int {
  engine::log::FileLog log;
  using engine::utility::PathProperty;
  if (
    config.is_log_file() && !log.open(PathProperty::get_module_directory() + PathProperty::get_module_name() + L".log")
  )
    engine::io::diagnostic("Config log unavailable\n");
  log.write("Initializing application.");
  Video video;
  if (!video.active) return 1;
  SDL_Rect bounds{};
  auto     display = SDL_GetPrimaryDisplay();
  auto     dpi     = std::max(1.f, SDL_GetDisplayContentScale(display));
  int      w = static_cast<int>(920 * dpi), h = static_cast<int>(688 * dpi);
  if (SDL_GetDisplayUsableBounds(display, &bounds)) {
    w = std::min(w, bounds.w - 32);
    h = std::min(h, bounds.h - 72);
  }
  using Window = std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)>;
  Window window(
    SDL_CreateWindow(
      "Danmakufu: New Classic", w, h, SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_RESIZABLE
    ),
    SDL_DestroyWindow
  );
  if (!window || !Session(config, window.get()).loop()) {
    log.write("Configuration window failed", engine::log::Level::error);
    return 1;
  }
  log.write("Application finalized.");
  return 0;
}
}  // namespace desktop
