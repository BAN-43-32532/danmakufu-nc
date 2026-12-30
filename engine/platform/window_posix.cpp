module;
#include <version>

module dnc.engine.platform;
import std;
import dnc.engine.session.presentation;
import dnc.vendor.sdl;

namespace ranges = std::ranges;

namespace engine::platform {
auto default_ui_language() noexcept -> std::string_view {
  int                                        count{};
  auto**                                     locales = SDL_GetPreferredLocales(&count);
  std::unique_ptr<void, decltype(&SDL_free)> owner{locales, SDL_free};
  if (locales && count > 0 && locales[0]->language) {
    std::string_view const language{locales[0]->language};
    if (language == "zh") return "zh-CN";
    if (language == "ja") return "ja";
  }
  return "en";
}

auto high_contrast() noexcept -> bool { return false; }

auto set_window_icon([[maybe_unused]] SDL_Window* target, [[maybe_unused]] WindowIcon kind) noexcept -> void {}

auto title_bar([[maybe_unused]] SDL_Window* owner, [[maybe_unused]] bool dark) noexcept -> void {}

struct Window::Impl::Native {};

Window::Impl::Impl() = default;

auto Window::Impl::sync_ime() noexcept -> void {
  if (!window) return;
  if (!ime.start_text()) {
    SDL_StopTextInput(window);
    text_started = false;
  }
  if (ime.start_text() && !text_started) { text_started = SDL_StartTextInput(window); }
}

Window::Impl::~Impl() {
  ime = {};
  if (window) sync_ime();
  if (window) SDL_DestroyWindow(window);
  if (video) SDL_QuitSubSystem(sdl::init_video);
}

auto client_bounds(std::uint32_t display) noexcept -> ClientBounds {
  SDL_Rect bounds{};
  if (!display || !SDL_GetDisplayUsableBounds(display, &bounds))
    return {std::numeric_limits<int>::max(), std::numeric_limits<int>::max()};
  auto const     scale          = ranges::max(1.f, SDL_GetDisplayContentScale(display));
  // Reserve a conventional 32 logical pixel caption before WM decoration
  // information is available. SDL refreshes the border measurements after creation.
  constexpr auto caption_height = 32.;
  auto           extra_h        = static_cast<int>(std::lround(caption_height * scale));
  int            extra_w{};
  return {ranges::max(1, bounds.w - extra_w), ranges::max(1, bounds.h - extra_h)};
}

auto native_window_handle(SDL_Window* window) noexcept -> void* {
  if (!window) return nullptr;
  return window;
}
}  // namespace engine::platform
