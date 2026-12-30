module dnc.engine.platform.desktop;
import std;
import dnc.engine.core.directory;
import dnc.engine.core.callback;
import dnc.engine.platform.console;
import dnc.engine.platform.order;
import dnc.vendor.sdl;
import dnc.vendor.font;
import dnc.engine.platform;
import dnc.engine.core.math;
import dnc.engine.asset.text;
import dnc.engine.asset.unicode;
import dnc.engine.stg.replay;
import dnc.engine.session.render_session;

namespace fs     = std::filesystem;
namespace ranges = std::ranges;

namespace engine::platform::desktop {
auto open_folder(std::string_view path) -> bool {
  std::error_code ec;
  auto            dir = fs::absolute(path, ec);
  return !ec && fs::is_directory(dir, ec) && SDL_OpenURL(("file://" + dir.generic_string()).c_str());
}

auto output(std::string_view text) -> void { console::emit(text); }

auto exists(std::string_view path) -> bool {
  std::error_code ec;
  return fs::exists(io::resolved(io::native_path(path)), ec);
}

auto environment(std::string_view key) -> std::string {
  auto const* p = SDL_GetEnvironmentVariable(SDL_GetEnvironment(), std::string{key}.c_str());
  return p ? p : "";
}

auto ticks() noexcept -> std::uint32_t { return static_cast<std::uint32_t>(SDL_GetTicks()); }

auto counter() noexcept -> std::int64_t { return static_cast<std::int64_t>(SDL_GetPerformanceCounter()); }

auto frequency() noexcept -> std::int64_t { return static_cast<std::int64_t>(SDL_GetPerformanceFrequency()); }

auto cycles() noexcept -> std::int64_t { return counter(); }

auto cycle_ms() noexcept -> double { return 1000. / static_cast<double>(frequency()); }

auto local_time() noexcept -> stg::ReplayDate {
  SDL_Time     now{};
  SDL_DateTime t{};
  if (!SDL_GetCurrentTime(&now) || !SDL_TimeToDateTime(now, &t, true)) return {};
  auto field = [](int v) { return static_cast<std::uint16_t>(v); };
  return {
    field(t.year),
    field(t.month),
    field(t.day_of_week),
    field(t.day),
    field(t.hour),
    field(t.minute),
    field(t.second),
    field(t.nanosecond / 1000000)
  };
}

auto foreground(SDL_Window* window) noexcept -> bool { return window && window == SDL_GetKeyboardFocus(); }

auto hide(SDL_Window* window) noexcept -> void {
  if (window) SDL_HideWindow(window);
}

auto client_size(SDL_Window* window, session::Extent& size) noexcept -> bool {
  return window && SDL_GetWindowSize(window, &size.width, &size.height);
}

auto cursor(SDL_Window* window) noexcept -> math::Vec2 {
  float x{}, y{};
  if (window) SDL_GetMouseState(&x, &y);
  return {x, y};
}

auto path_less(std::string_view a, std::string_view b) -> bool { return path_before(a, b); }

struct FontContext {
  std::mutex       gate;
  font::Collection faces;
};

auto layout_fonts() -> Fonts { return std::make_unique<FontContext>(); }

namespace {
auto style_of(text::FontStyle const& style) -> font::Style {
  auto const name = text::to_utf8(style.family).value_or("");
  return {.family = std::string{font::canonical(name)}, .weight = style.weight, .italic = style.italic != 0};
}

auto size_face(Fonts const& fonts, font::Style& face, int height) -> int {
  auto const size = fonts->faces.metrics(face, ranges::clamp(height, -4096, 4096));
  face.pixels     = size.em_pixels;
  return size.cell_height;
}
}  // namespace

auto RemoveFont::operator()(void* handle) const noexcept -> void {
  std::scoped_lock lock{owner->gate};
  owner->faces.remove(handle);
}

auto install_font(std::span<std::byte> bytes, Fonts const& fonts) noexcept -> Font {
  std::scoped_lock lock{fonts->gate};
  return Font{fonts->faces.install(bytes), RemoveFont{fonts}};
}

auto resolve_font_face(text::FontStyle const& style, Fonts const& fonts) -> std::wstring {
  auto const       face = style_of(style);
  std::scoped_lock lock{fonts->gate};
  auto             name = fonts->faces.family(face);
  return text::from_utf8(name.empty() ? face.family : name).value_or(style.family);
}

auto with_metrics(text::FontStyle const&, FunctionRef<void(text::Measure, MeasureGlyph)> layout, Fonts const& fonts)
  -> void {
  auto advance = [&](font::Style const& face, char32_t c) {
    if (auto g = fonts->faces.glyph(face, c, false)) return g->advance;
    return c < 128 ? (face.pixels + 1) / 2 : face.pixels;
  };
  auto measure = [&](std::wstring_view value, text::FontStyle const& style) {
    std::scoped_lock lock{fonts->gate};
    auto             face = style_of(style);
    auto const       cell = size_face(fonts, face, style.height);
    std::int64_t     width{};
    if (auto run = text::to_utf32(value))
      for (auto c: *run) width += advance(face, c);
    return text::Extent{text::clamp_pixel(width), cell};
  };
  auto glyph = [&](text::GlyphCacheKey const& key) -> std::optional<runtime::GlyphMetrics> {
    std::scoped_lock lock{fonts->gate};
    auto             face = style_of(key.font);
    size_face(fonts, face, key.font.height);
    return runtime::GlyphMetrics{face.pixels, advance(face, key.code)};
  };
  layout(measure, glyph);
}

auto units(std::string_view value) -> int {
  int count{};
  if (auto wide = text::from_utf8(value))
    if (auto run = text::to_utf32(*wide))
      for (auto c: *run) count += c < 128 || (c >= 0xff61 && c <= 0xff9f) ? 1 : 2;
  return count;
}
}  // namespace engine::platform::desktop
