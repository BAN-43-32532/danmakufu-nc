export module dnc.engine.platform.desktop;
import std;
import dnc.vendor.sdl;
import dnc.engine.platform;
import dnc.engine.stg.replay;
import dnc.engine.session.render_session;

export namespace engine::platform::desktop {
auto output(std::string_view text) -> void;
auto open_folder(std::string_view path) -> bool;
auto exists(std::string_view path) -> bool;
auto environment(std::string_view key) -> std::string;
auto ticks() noexcept -> std::uint32_t;
auto counter() noexcept -> std::int64_t;
auto frequency() noexcept -> std::int64_t;
auto local_time() noexcept -> engine::stg::ReplayDate;
auto foreground(SDL_Window* window) noexcept -> bool;
auto hide(SDL_Window* window) noexcept -> void;
auto client_size(SDL_Window* window, engine::session::Extent& size) noexcept -> bool;
auto cursor(SDL_Window* window) noexcept -> engine::math::Vec2;
auto path_less(std::string_view a, std::string_view b) -> bool;

struct RemoveFont {
  auto operator()(void* handle) const noexcept -> void;
};

using Font = std::unique_ptr<void, RemoveFont>;
auto                          install_font(std::span<std::byte> bytes) noexcept -> Font;
inline constexpr int          bold            = 700;
inline constexpr std::uint8_t default_charset = 1;

auto resolve_font_face(engine::text::FontStyle const& font) -> std::wstring;

using MeasureGlyph =
  std::function_ref<std::optional<engine::runtime::GlyphMetrics>(engine::text::GlyphCacheKey const&)>;
auto with_metrics(
  engine::text::FontStyle const&                               font,
  std::function_ref<void(engine::text::Measure, MeasureGlyph)> layout
) -> void;
auto units(std::string_view text) -> int;
}  // namespace engine::platform::desktop
