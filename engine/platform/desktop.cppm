export module dnc.engine.platform.desktop;
import std;
import dnc.engine.core.callback;
import dnc.vendor.sdl;
import dnc.engine.platform;
import dnc.engine.stg.replay;
import dnc.engine.session.render_session;

export namespace engine::platform::desktop {
[[nodiscard]] inline auto log_file(std::string_view root, std::string_view module_name) -> std::string {
#ifdef __EMSCRIPTEN__
  static_cast<void>(root);
  static_cast<void>(module_name);
  return "/dnc.log";
#else
  return std::format("{}{}.log", root, module_name);
#endif
}

inline auto reset_fpu() noexcept -> void {
#if defined(__x86_64__) || defined(__i386__)
  __asm__ volatile("finit");
#endif
}

auto output(std::string_view text) -> void;
auto open_folder(std::string_view path) -> bool;
auto exists(std::string_view path) -> bool;
auto environment(std::string_view key) -> std::string;
auto ticks() noexcept -> std::uint32_t;
auto cycles() noexcept -> std::int64_t;
auto cycle_ms() noexcept -> double;
auto counter() noexcept -> std::int64_t;
auto frequency() noexcept -> std::int64_t;
auto local_time() noexcept -> engine::stg::ReplayDate;
auto foreground(SDL_Window* window) noexcept -> bool;
auto hide(SDL_Window* window) noexcept -> void;
auto client_size(SDL_Window* window, engine::session::Extent& size) noexcept -> bool;
auto cursor(SDL_Window* window) noexcept -> engine::math::Vec2;
auto path_less(std::string_view a, std::string_view b) -> bool;

// Registration handles can outlive a layout call. The final handle or owning
// application releases the collection after the last face is removed.
struct FontContext;
using Fonts = std::shared_ptr<FontContext>;
[[nodiscard]] auto layout_fonts() -> Fonts;
struct RemoveFont {
  Fonts owner{};
  auto operator()(void* handle) const noexcept -> void;
};

using Font = std::unique_ptr<void, RemoveFont>;
auto                          install_font(std::span<std::byte> bytes, Fonts const& fonts) noexcept -> Font;
inline constexpr int          bold            = 700;
inline constexpr std::uint8_t default_charset = 1;

// Match the LOGFONT fields used by Metrics. Paint and border changes reuse the same face.
struct FontFaceLess {
  [[nodiscard]] auto
  operator()(engine::text::FontStyle const& left, engine::text::FontStyle const& right) const noexcept -> bool {
    if (left.family != right.family) return left.family < right.family;
    auto const attributes = [](engine::text::FontStyle const& f) {
      return std::to_array<int>(
        {f.height,
         f.width,
         f.escapement,
         f.orientation,
         f.weight,
         f.italic,
         f.underline,
         f.strike,
         f.charset,
         f.output,
         f.clip,
         f.quality,
         f.pitch}
      );
    };
    return attributes(left) < attributes(right);
  }
};

using FontFaceCache = std::map<engine::text::FontStyle, std::wstring, FontFaceLess>;

auto resolve_font_face(engine::text::FontStyle const& font, Fonts const& fonts = layout_fonts()) -> std::wstring;

using MeasureGlyph =
  engine::FunctionRef<std::optional<engine::runtime::GlyphMetrics>(engine::text::GlyphCacheKey const&)>;
auto with_metrics(
  engine::text::FontStyle const&                                 font,
  engine::FunctionRef<void(engine::text::Measure, MeasureGlyph)> layout,
  Fonts const&                                                   fonts = layout_fonts()
) -> void;
auto units(std::string_view text) -> int;
}  // namespace engine::platform::desktop
