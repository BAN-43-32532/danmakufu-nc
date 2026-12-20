module;
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_video.h>

module dnc.engine.platform;
import std;

namespace engine::platform {
struct Window::Impl {
  SDL_Window* window{};
  bool        video{};

  ~Impl() {
    if (window) SDL_DestroyWindow(window);
    if (video) SDL_QuitSubSystem(SDL_INIT_VIDEO);
  }
};

Window::Window()                                     = default;
Window::~Window()                                    = default;
Window::Window(Window&&) noexcept                    = default;
auto Window::operator=(Window&&) noexcept -> Window& = default;

auto Window::open(WindowConfig const& config) -> status {
  if (impl_ || config.width <= 0 || config.height <= 0) return std::unexpected(error::invalid_argument);
  SDL_SetHint("SDL_WINDOWS_DPI_AWARENESS", "permonitorv2");
  SDL_SetHint(SDL_HINT_WINDOWS_RAW_KEYBOARD, "1");
  impl_        = std::make_unique<Impl>();
  impl_->video = SDL_InitSubSystem(SDL_INIT_VIDEO);
  if (!impl_->video) {
    impl_.reset();
    return std::unexpected(error::platform_unavailable);
  }
  SDL_Rect bounds{};
  double   scale = 1;
  if (auto const primary = SDL_GetPrimaryDisplay(); primary && SDL_GetDisplayUsableBounds(primary, &bounds)) {
    auto const dpi_scale = std::max(1.F, SDL_GetDisplayContentScale(primary));
    auto const margin    = static_cast<int>(std::lround(48.0 * static_cast<double>(dpi_scale)));
    scale                = std::min(
      {1.0,
       static_cast<double>(bounds.w) / config.width,
       static_cast<double>(std::max(1, bounds.h - margin)) / config.height}
    );
  }
  auto const width  = std::max(1, static_cast<int>(std::round(config.width * scale)));
  auto const height = std::max(1, static_cast<int>(std::round(config.height * scale)));
  impl_->window     = SDL_CreateWindow(
    config.title.c_str(), width, height, SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN | config.flags
  );
  if (!impl_->window || !native_handle() || (config.fullscreen && !SDL_SetWindowFullscreen(impl_->window, true))) {
    impl_.reset();
    return std::unexpected(error::platform_unavailable);
  }
  return {};
}

auto Window::show() -> status {
  if (!impl_ || !SDL_ShowWindow(impl_->window)) return std::unexpected(error::platform_unavailable);
  return {};
}

auto Window::toggle_fullscreen() -> status {
  if (!impl_) return std::unexpected(error::invalid_handle);
  auto* window = impl_->window;
  if (!SDL_SetWindowFullscreen(window, !(SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN)))
    return std::unexpected(error::platform_unavailable);
  return {};
}

auto Window::native_handle() const -> void* {
  if (!impl_) return nullptr;
  auto const props = SDL_GetWindowProperties(impl_->window);
  return props ? SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr) : nullptr;
}

auto Window::display_id() const -> std::uint32_t { return impl_ ? SDL_GetDisplayForWindow(impl_->window) : 0; }

auto Window::metrics() const -> WindowMetrics {
  WindowMetrics info{};
  if (impl_) {
    auto* window = impl_->window;
    SDL_GetWindowSize(window, &info.width, &info.height);
    SDL_GetWindowSizeInPixels(window, &info.pixel_width, &info.pixel_height);
    if (auto const scale = SDL_GetWindowDisplayScale(window); scale > 0) info.display_scale = scale;
    info.rate = display_rate({.display_id = SDL_GetDisplayForWindow(window)});
  }
  return info;
}

auto Window::refresh_metrics(SDL_Event const& event, WindowMetrics& current) const -> bool {
  if (!impl_) return false;
  if (
    event.type != SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED
    && event.type != SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED
    && event.type != SDL_EVENT_WINDOW_DISPLAY_CHANGED
  )
    return false;
  if (event.window.windowID != SDL_GetWindowID(impl_->window)) return false;
  current = metrics();
  return true;
}
}  // namespace engine::platform
