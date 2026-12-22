export module dnc.engine.runtime.graphics;
import std;
import dnc.engine.render_session;
import dnc.engine.geometry;
import dnc.engine.render_types;
import dnc.engine.runtime.texture;
import dnc.engine.image;

export namespace engine::runtime {
struct GraphicsHost: session::RenderSession {
  using RenderSession::RenderSession;
  enum class CapturePhase : std::uint8_t { read, write };

  struct Capture {
    graphics::RenderTargetHandle    handle{};
    std::wstring_view               path;
    std::optional<graphics::Region> rect;
    std::string*                    report{};
  };

  [[nodiscard]] auto capture_frame(Capture capture, auto timed) -> bool {
    flush();
    image::Image pixels;
    if (!timed(CapturePhase::read, [&] { return readback(capture.handle, pixels, capture.rect); })) return false;
    if (!capture.path.empty() && !timed(CapturePhase::write, [&] {
      return save_bitmap(std::wstring(capture.path), pixels);
    }))
      return false;
    return !capture.report || report_capture(pixels, *capture.report);
  }

  void submit_draw(session::VertexStream stream, TextureEntry const* texture, auto observe) {
    if (!active() || stream.count <= 0 || !stream.vertices) return;
    auto        delayed = texture && !texture->loaded() ? texture->asset() : nullptr;
    auto const& owner   = !texture || delayed || !texture->loaded() ? delayed : texture->image;
    observe(stream);
    session::submit(*this, stream, owner);
  }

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
