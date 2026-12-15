module;
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <type_traits>
#include <vector>
export module dnh.engine.graphics;
import dnh.engine.core.types;
import dnh.engine.math;

export namespace engine::graphics {
struct TextureHandle {
  std::uint32_t index{}, generation{};
  auto          operator==(TextureHandle const&) const -> bool = default;
};

static_assert(sizeof(TextureHandle) == 8);

struct BufferHandle {
  std::uint32_t index{}, generation{};
  auto          operator==(BufferHandle const&) const -> bool = default;
};

static_assert(sizeof(BufferHandle) == 8);

struct RenderTargetHandle {
  std::uint32_t index{}, generation{};
  auto          operator==(RenderTargetHandle const&) const -> bool = default;
};

static_assert(sizeof(RenderTargetHandle) == 8);

struct PipelineHandle {
  std::uint32_t index{}, generation{};
  auto          operator==(PipelineHandle const&) const -> bool = default;
};

static_assert(sizeof(PipelineHandle) == 8);
enum class pixel_format : std::uint8_t { rgba8_unorm, bgra8_unorm, r8_unorm, d24_unorm_s8_uint };
// The first eight entries follow Woo. The rest describe extended compositing operations.
enum class blend_mode : std::uint8_t {
  opaque,
  alpha,
  add_rgb,
  add_argb,
  multiply,
  subtract,
  shadow,
  inv_destrgb,
  premultiplied_alpha,
  screen,
  darken,
  lighten,
  subtract_rgb,
  source_minus_dest,
  dest_over,
  source_in,
  dest_in,
  exclusive_or
};
enum class blend_factor : std::uint8_t {
  zero,
  one,
  src_alpha,
  inv_src_alpha,
  src_color,
  inv_src_color,
  inv_dest_color,
  dest_alpha,
  inv_dest_alpha
};
enum class blend_operation : std::uint8_t { add, subtract, reverse_subtract, minimum, maximum };

struct BlendSpec {
  blend_factor    source, destination;
  blend_operation operation{blend_operation::add};
};

consteval auto blend_spec(blend_mode mode) -> BlendSpec {
  using enum blend_factor;
  constexpr BlendSpec specs[]{
    {one, zero},
    {src_alpha, inv_src_alpha},
    {one, one},
    {src_alpha, one},
    {zero, src_color},
    {src_alpha, one, blend_operation::reverse_subtract},
    {zero, inv_src_color},
    {inv_dest_color, inv_src_color},
    {one, inv_src_alpha},
    {one, inv_src_color},
    {one, one, blend_operation::minimum},
    {one, one, blend_operation::maximum},
    {one, one, blend_operation::reverse_subtract},
    {one, one, blend_operation::subtract},
    {inv_dest_alpha, one},
    {dest_alpha, zero},
    {zero, src_alpha},
    {inv_dest_alpha, inv_src_alpha}
  };
  return specs[static_cast<unsigned>(mode)];
}

// Colors are numeric ARGB. Each consecutive triple forms one triangle.
struct Vertex2d {
  float         x, y, z, u, v;
  std::uint32_t color;
};

static_assert(std::is_standard_layout_v<Vertex2d> && sizeof(Vertex2d) == 24);
static_assert(
  offsetof(Vertex2d, x) == 0
  && offsetof(Vertex2d, y) == 4
  && offsetof(Vertex2d, z) == 8
  && offsetof(Vertex2d, u) == 12
  && offsetof(Vertex2d, v) == 16
  && offsetof(Vertex2d, color) == 20
);

struct ClearTarget {
  math::Color color{};
  bool        enabled{true};
};

struct Draw2d {
  std::vector<Vertex2d> vertices;
  TextureHandle         texture{};
  blend_mode            blend{};
};

// A default target selects the current back buffer in windowed mode.
struct RenderPass {
  RenderTargetHandle  target{};
  ClearTarget         clear{};
  std::vector<Draw2d> draws;
};

struct RenderFrame {
  std::vector<RenderPass> passes;
};

struct DeviceConfig {
  void*         native_window{};
  std::uint32_t width{}, height{};
  bool          prefer_warp{}, enable_debug_layer{}, enable_gbv{}, allow_tearing{true};
};

struct FrameTelemetry {
  std::string   adapter_name;
  bool          is_warp{};
  std::uint64_t frames_presented{};
  std::int64_t  present_p99_ns{};
  std::uint64_t present_spikes_over_20_83ms{}, retired_resources{}, pending_retirements{};
  bool          device_removed{};
  std::int32_t  last_hresult{};
  bool          debug_layer_active{}, gbv_active{};
  std::uint64_t debug_error_count{};
};

template<class backend_type>
concept render_backend = requires(
  backend_type&              backend,
  backend_type const&        view,
  DeviceConfig const&        config,
  std::uint32_t&             width,
  std::uint32_t&             height,
  pixel_format               format,
  std::span<std::byte const> rgba,
  TextureHandle              texture,
  RenderTargetHandle         target,
  RenderFrame const&         frame,
  std::vector<std::uint8_t>& out
) {
  { backend.initialize(config) } -> std::same_as<status>;
  { backend.resize(width, height) } -> std::same_as<status>;
  { backend.create_texture(width, height, format, rgba) } -> std::same_as<result<TextureHandle>>;
  { backend.destroy_texture(texture) } -> std::same_as<status>;
  { backend.create_render_target(width, height) } -> std::same_as<result<RenderTargetHandle>>;
  { view.render_target_texture(target) } -> std::same_as<result<TextureHandle>>;
  { backend.destroy_render_target(target) } -> std::same_as<status>;
  { backend.submit(frame) } -> std::same_as<status>;
  { backend.present() } -> std::same_as<status>;
  { backend.wait_for_frame() } -> std::same_as<status>;
  { backend.drain_retired_step() } -> std::same_as<bool>;
  { backend.readback_rgba(target, width, height, out) } -> std::same_as<status>;
  { view.telemetry() } -> std::same_as<FrameTelemetry>;
};

class D3d12Backend {
 public:
  D3d12Backend();
  ~D3d12Backend();
  D3d12Backend(D3d12Backend&&) noexcept;
  auto operator=(D3d12Backend&&) noexcept -> D3d12Backend&;
  auto initialize(DeviceConfig const& config) -> status;
  auto resize(std::uint32_t width, std::uint32_t height) -> status;
  auto create_texture(std::uint32_t width, std::uint32_t height, pixel_format format, std::span<std::byte const> rgba)
    -> result<TextureHandle>;
  auto destroy_texture(TextureHandle texture) -> status;
  auto create_render_target(std::uint32_t width, std::uint32_t height) -> result<RenderTargetHandle>;
  auto render_target_texture(RenderTargetHandle target) const -> result<TextureHandle>;
  auto destroy_render_target(RenderTargetHandle target) -> status;
  auto submit(RenderFrame const& frame) -> status;
  auto present() -> status;
  auto wait_for_frame() -> status;
  auto drain_retired_step() -> bool;
  auto
  readback_rgba(RenderTargetHandle target, std::uint32_t& width, std::uint32_t& height, std::vector<std::uint8_t>& out)
    -> status;
  auto telemetry() const -> FrameTelemetry;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

static_assert(render_backend<D3d12Backend>);

template<render_backend backend_type>
class Renderer {
 public:
  auto initialize(DeviceConfig const& config) -> status { return backend_.initialize(config); }

  auto resize(std::uint32_t width, std::uint32_t height) -> status { return backend_.resize(width, height); }

  auto create_texture(std::uint32_t width, std::uint32_t height, pixel_format format, std::span<std::byte const> rgba)
    -> result<TextureHandle> {
    return backend_.create_texture(width, height, format, rgba);
  }

  auto destroy_texture(TextureHandle texture) -> status { return backend_.destroy_texture(texture); }

  auto create_render_target(std::uint32_t width, std::uint32_t height) -> result<RenderTargetHandle> {
    return backend_.create_render_target(width, height);
  }

  auto render_target_texture(RenderTargetHandle target) const -> result<TextureHandle> {
    return backend_.render_target_texture(target);
  }

  auto destroy_render_target(RenderTargetHandle target) -> status { return backend_.destroy_render_target(target); }

  auto submit(RenderFrame const& frame) -> status { return backend_.submit(frame); }

  auto present() -> status { return backend_.present(); }

  auto wait_for_frame() -> status { return backend_.wait_for_frame(); }

  auto drain_retired_step() -> bool { return backend_.drain_retired_step(); }

  auto
  readback_rgba(RenderTargetHandle target, std::uint32_t& width, std::uint32_t& height, std::vector<std::uint8_t>& out)
    -> status {
    return backend_.readback_rgba(target, width, height, out);
  }

  auto telemetry() const -> FrameTelemetry { return backend_.telemetry(); }

 private:
  backend_type backend_;
};
}  // namespace engine::graphics
