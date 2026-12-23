export module dnc.app.platform;
import std;
import dnc.engine.stg.replay;
import dnc.engine.session.render_session;

export namespace desktop {
auto output(std::string_view text) -> void;
auto exists(std::wstring const& path) -> bool;
auto environment(wchar_t const* key) -> std::wstring;
auto ticks() noexcept -> std::uint32_t;
auto counter() noexcept -> std::int64_t;
auto frequency() noexcept -> std::int64_t;
auto local_time() noexcept -> engine::stg::ReplayDate;
auto foreground() noexcept -> void*;
auto hide(void* window) noexcept -> void;
auto set_icons(void* window) noexcept -> void;
auto client_size(void* window, engine::session::Extent& size) noexcept -> bool;
auto cursor(void* window) noexcept -> engine::math::Vec2;
auto path_less(std::wstring const& a, std::wstring const& b) noexcept -> bool;

struct RemoveFont {
  auto operator()(void* handle) const noexcept -> void;
};

using Font = std::unique_ptr<void, RemoveFont>;
auto                          install_font(std::span<std::byte> bytes) noexcept -> Font;
inline constexpr int          bold            = 700;
inline constexpr std::uint8_t default_charset = 1;

using MeasureGlyph =
  std::function_ref<std::optional<engine::runtime::GlyphMetrics>(engine::text::GlyphCacheKey const&)>;
auto with_metrics(
  engine::text::FontStyle const&                               font,
  std::function_ref<void(engine::text::Measure, MeasureGlyph)> layout
) -> void;
auto units(std::wstring_view text) -> int;
}  // namespace desktop
