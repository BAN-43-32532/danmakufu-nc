export module dnc.engine.runtime.render_host;
import std;
export import dnc.engine.runtime.graphics;
export import dnc.engine.runtime.texture;
export import dnc.engine.shader.state;
export import dnc.engine.render_session;
export import dnc.engine.geometry;
import dnc.engine.runtime.vfs_host;

export namespace engine::runtime {
[[nodiscard]] auto skin_source() noexcept -> std::string_view;

struct ShaderSource {
  std::wstring const& key;
  std::wstring const& label;
  std::string const*  text{};
};

[[nodiscard]] auto compile_shader(GraphicsHost& host, VfsHost* files, ShaderSource input) -> shader::BuildResult;

class ShaderHost {
  shader::ShaderInstanceState state_;
  std::vector<TextureRef>     textures_;
  std::vector<std::size_t>    available_;

 public:
  void technique(std::string name) { state_.technique(std::move(name)); }

  void               set(std::string name, shader::ShaderParameterValue value);
  void               texture(std::string name, TextureRef value);
  [[nodiscard]] auto texture_at(std::string_view name) const -> TextureRef;
  [[nodiscard]] auto bind(GraphicsHost& host, std::shared_ptr<preload::GpuEffect> const& effect, int pass) const
    -> bool;
  static void unbind(GraphicsHost& host);
};

struct ObjectDraw {
  session::Primitive primitive{session::Primitive::triangles};
  bool               list{}, sprite{};
};

struct RenderHost {
  GraphicsHost&      graphics;
  math::Mat4 const*  camera{};
  bool               linear{};
  [[nodiscard]] auto world(session::Transform3D const& transform, bool screen) const -> math::Mat4;
  [[nodiscard]] auto
  expand(session::SpriteList2DBuffer& buffer, session::Transform3D const& transform, ObjectDraw draw) const
    -> session::VertexStream;

  void normal(session::Transform3D const& transform, bool screen, auto submit) const {
    auto const view = graphics.view, projection = graphics.projection;
    auto const fog = graphics.fog.enabled;
    if (screen) {
      graphics.fog.enabled = false;
      session::Transform3D::coordinate_matrices(graphics);
    }
    graphics.world = world(transform, screen);
    submit();
    if (screen) {
      graphics.view        = view;
      graphics.projection  = projection;
      graphics.fog.enabled = fog;
    }
  }

  void submit(session::VertexStream stream, TextureEntry const* texture, auto observe) const {
    stream.linear = linear;
    graphics.submit_draw(stream, texture, observe);
  }
};
}  // namespace engine::runtime
