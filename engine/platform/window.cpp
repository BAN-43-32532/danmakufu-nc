module dnc.engine.platform;
import std;
import dnc.engine.session.presentation;
import dnc.engine.platform.target;
import dnc.vendor.sdl;

namespace ranges = std::ranges;

namespace engine::platform {
auto normalize_arguments(int argc, char const* const* argv) -> std::vector<std::string_view> {
  if (argc <= 0 || !argv) return {};
  std::vector<std::string_view> arguments;
  arguments.reserve(static_cast<std::size_t>(argc));
  for (int index{}; index < argc; ++index) arguments.emplace_back(argv[index] ? argv[index] : "");
  return arguments;
}

Window::Window()                                     = default;
Window::~Window()                                    = default;
Window::Window(Window&&) noexcept                    = default;
auto Window::operator=(Window&&) noexcept -> Window& = default;

auto Window::open(WindowConfig const& config) -> status {
  if (impl_ || config.width <= 0 || config.height <= 0) return std::unexpected(error::invalid_argument);
  SDL_SetHint("SDL_WINDOWS_DPI_AWARENESS", "permonitorv2");
  SDL_SetHint(sdl::hint_windows_raw_keyboard, "1");
  impl_        = std::make_unique<Impl>();
  impl_->video = SDL_InitSubSystem(sdl::init_video);
  if (!impl_->video) {
    impl_.reset();
    return std::unexpected(error::platform_unavailable);
  }
  if constexpr (target::browser) {
    // The host supplies physical pixels to SDL_SetWindowSize. Asking SDL to
    // scale by devicePixelRatio again would also double-scale pointer input.
    impl_->window = sdl::create_on_display(
      config.title.c_str(),
      config.logical_width,
      config.logical_height,
      sdl::window_hidden | config.flags,
      SDL_GetPrimaryDisplay()
    );
    if (!impl_->window) {
      impl_.reset();
      return std::unexpected(error::platform_unavailable);
    }
  } else {
    auto const primary = SDL_GetPrimaryDisplay();
    auto       display = primary;
    float      mx{}, my{};
    SDL_GetGlobalMouseState(&mx, &my);
    SDL_Point const cursor{.x = static_cast<int>(std::lround(mx)), .y = static_cast<int>(std::lround(my))};
    if (auto const hovered = SDL_GetDisplayForPoint(&cursor)) display = hovered;
    auto [max_w, max_h] = client_bounds(display);
    auto sizes          = presentation::window_size_presets(config.logical_width, config.logical_height);
    for (auto const [cw, ch]: config.custom_sizes) sizes.push_back({cw, ch});
    ranges::sort(sizes, {}, [](auto size) { return std::pair{size.width, size.height}; });
    sizes.erase(ranges::unique(sizes).begin(), sizes.end());
    auto [width, height] = presentation::fit_window({config.width, config.height}, {max_w, max_h}, sizes);
    impl_->window        = sdl::create_on_display(
      config.title.c_str(), width, height, sdl::window_high_pixel_density | sdl::window_hidden | config.flags, display
    );
    if (!impl_->window || !native_handle()) {
      impl_.reset();
      return std::unexpected(error::platform_unavailable);
    }
    if (display && display != primary && !config.fullscreen) {
      SDL_Rect usable{};
      if (SDL_GetDisplayUsableBounds(display, &usable)) {
        int top{}, left{}, bottom{}, right{};
        SDL_GetWindowBordersSize(impl_->window, &top, &left, &bottom, &right);
        auto const pos_x = usable.x + left + ranges::max(0, (usable.w - left - right - width) / 2);
        auto const pos_y = usable.y + top + ranges::max(0, (usable.h - top - bottom - height) / 2);
        SDL_SetWindowPosition(impl_->window, pos_x, pos_y);
      }
    }
    if (config.fullscreen && !SDL_SetWindowFullscreen(impl_->window, true)) {
      impl_.reset();
      return std::unexpected(error::platform_unavailable);
    }
  }
  impl_->ime = {.disabled = config.disable_ime, .focused = SDL_GetKeyboardFocus() == impl_->window};
  impl_->sync_ime();
  return {};
}

auto Window::set_ime_policy(bool disable_ime) noexcept -> void {
  if (impl_ && std::exchange(impl_->ime.disabled, disable_ime) != disable_ime) impl_->sync_ime();
}

auto Window::set_ime_focus(bool focused) noexcept -> void {
  if (impl_ && std::exchange(impl_->ime.focused, focused) != focused) impl_->sync_ime();
}

auto Window::set_ime_text_input(bool active) noexcept -> void {
  if (impl_ && std::exchange(impl_->ime.text_input, active) != active) impl_->sync_ime();
}

auto Window::set_ime_enabled(bool enabled) noexcept -> void { set_ime_policy(!enabled); }

auto Window::ime_enabled() const noexcept -> bool { return !impl_ || !impl_->ime.suppress(); }

auto Window::show() -> status {
  if (!impl_ || !SDL_ShowWindow(impl_->window)) return std::unexpected(error::platform_unavailable);
  set_ime_focus(SDL_GetKeyboardFocus() == impl_->window);
  return {};
}

auto Window::set_title(std::string const& title) -> void {
  if (impl_ && impl_->window) SDL_SetWindowTitle(impl_->window, title.c_str());
}

auto Window::toggle_fullscreen() -> status {
  if constexpr (target::browser) return {};
  if (!impl_) return std::unexpected(error::invalid_handle);
  auto* window = impl_->window;
  if (!SDL_SetWindowFullscreen(window, !(SDL_GetWindowFlags(window) & sdl::window_fullscreen)))
    return std::unexpected(error::platform_unavailable);
  return {};
}

auto Window::sdl_window() const noexcept -> SDL_Window* { return impl_ ? impl_->window : nullptr; }

auto Window::native_handle() const -> void* { return native_window_handle(sdl_window()); }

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
    && event.type != SDL_EVENT_WINDOW_HDR_STATE_CHANGED
  )
    return false;
  if (event.window.windowID != SDL_GetWindowID(impl_->window)) return false;
  current = metrics();
  return true;
}
}  // namespace engine::platform
