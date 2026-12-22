export module dnc.engine.runtime.graphics;
import std;
import dnc.engine.render_session;
import dnc.engine.geometry;

export namespace engine::runtime {
struct GraphicsHost: session::RenderSession {
  using RenderSession::RenderSession;
  std::vector<std::shared_ptr<preload::GpuImage>> stack;
  std::shared_ptr<preload::GpuImage>              target;
  [[nodiscard]] auto open(void* window, session::Extent logical, session::Extent client) -> bool;
  [[nodiscard]] auto finish(bool display) -> bool;
  void               reset_state(math::Mat4 const& camera);
  void               clear_area(graphics::Region rect);
  [[nodiscard]] auto select_target(std::shared_ptr<preload::GpuImage> const& image) -> bool;
  [[nodiscard]] auto push_target(std::shared_ptr<preload::GpuImage> const& image) -> bool;
  [[nodiscard]] auto pop_target() -> bool;
  void               reset_targets();
  void               set_blend(unsigned mode) noexcept;
  void               set_filter(unsigned mode) noexcept;
  void               set_fog(bool enabled, std::uint32_t color, math::Vec2 range);
  void               set_viewport(session::Viewport value) noexcept;
  [[nodiscard]] auto presentation_rect(session::Extent client) const noexcept -> graphics::Region;
  [[nodiscard]] auto screen_point(graphics::Region rect, math::Vec2 pos) const noexcept -> std::array<int, 2>;
};
}  // namespace engine::runtime
