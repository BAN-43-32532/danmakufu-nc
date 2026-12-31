module dnc.engine.session.entity;
import std;
import dnc.engine.core.callback;
import dnc.engine.core.directory;
import dnc.engine.core.type;
import dnc.engine.core.math;

namespace ranges = std::ranges;

namespace engine::dx {
auto Texture::request(std::string const& path, ImageRequest mode) -> bool {
  data = device && device->image ? device->image(path, mode) : nullptr;
  return data != nullptr;
}

auto Device::get_texture(std::string const& path) -> Image {
  auto ref    = std::make_unique<Texture>();
  ref->device = this;
  if (!ref->request(path, ImageRequest::named)) return {};
  return ref;
}

auto Shader::create_from_file(std::string const& file) -> bool {
  if (!device || !device->program || !device->program(*this, file) || !effect) return false;
  path = file;
  if (!effect->program.techniques.empty()) set_technique(effect->program.techniques.front().name);
  return true;
}

auto Mesh::create_from_file(std::string const& path) -> bool {
  return device && device->model && device->model(*this, path);
}

auto Device::activate(Shader* shader, int pass) -> void {
  if (
    auto* graphics = services.graphics;
    graphics && (!shader || !shader->effect || !shader->bind(*graphics, shader->effect, pass))
  )
    runtime::ShaderHost::unbind(*graphics);
}

auto Shader::begin_effect(int pass) -> void {
  if (device)
    device->passes.begin(this, pass, [this](Shader*) { device->activate(nullptr, 0); }, [this](Shader* s, int p) {
      device->activate(s, p);
    });
}

auto Shader::end_effect() -> void {
  if (device && !device->passes.end(this, [this](Shader*) { device->activate(nullptr, 0); }, [this](Shader* s, int p) {
    device->activate(s, p);
  }) && device->failure)
    device->failure("EndShader failed");
}

auto Device::set_render_target(Image const& image_ref) -> void {
  if (!allow_target_change && target && image_ref != target) return;
  if (select) {
    select(image_ref);
    target = image_ref;
    return;
  }
  auto* graphics = services.graphics;
  auto  surface  = image_ref && image_ref->data ? image_ref->data->asset() : nullptr;
  if (!graphics || (image_ref && !surface) || !graphics->select_target(surface)) {
    if (failure) failure("Invalid render target");
    return;
  }
  target = image_ref;
}

auto Device::with_render_target(Image const& image_ref, engine::FunctionRef<void()> render) -> void {
  auto* host{services.graphics};
  if (!host) return;

  struct SavedState {
    session::Viewport       viewport{};
    math::Mat4              world{}, view{}, projection{};
    graphics::FogParams     fog{};
    session::Light          light{};
    session::Material       material{};
    bool                    target_change{}, specular{}, lighting{}, depth{}, write_depth{};
    unsigned                shade{}, fill{};
    unsigned                cull{}, blend{}, filter{};
    float                   threshold{};
    graphics::alpha_compare comparison{};
    std::array<int, 3>      object_filters{};
  };

  auto const       previous{target};
  auto const       projection{services.camera ? *services.camera : session::Camera3D{}};
  auto const       plane{services.camera2d ? *services.camera2d : session::Camera2D{}};
  SavedState const saved{
    .viewport       = host->viewport,
    .world          = host->world,
    .view           = host->view,
    .projection     = host->projection,
    .fog            = host->fog,
    .light          = host->light,
    .material       = host->material,
    .target_change  = allow_target_change,
    .specular       = host->specular,
    .lighting       = host->lighting,
    .depth          = host->depth,
    .write_depth    = host->write_depth,
    .shade          = host->shade,
    .fill           = host->fill,
    .cull           = host->cull,
    .blend          = host->blend,
    .filter         = host->filter,
    .threshold      = host->threshold,
    .comparison     = host->comparison,
    .object_filters = host->object_filters,
  };
  set_render_target(image_ref);
  if (target != image_ref) return;
  auto restore = [&] {
    allow_target_change = true;
    set_render_target(previous);
    allow_target_change  = saved.target_change;
    host->light          = saved.light;
    host->material       = saved.material;
    host->specular       = saved.specular;
    host->shade          = saved.shade;
    host->fill           = saved.fill;
    host->viewport       = saved.viewport;
    host->world          = saved.world;
    host->view           = saved.view;
    host->projection     = saved.projection;
    host->fog            = saved.fog;
    host->lighting       = saved.lighting;
    host->depth          = saved.depth;
    host->write_depth    = saved.write_depth;
    host->cull           = saved.cull;
    host->blend          = saved.blend;
    host->filter         = saved.filter;
    host->threshold      = saved.threshold;
    host->comparison     = saved.comparison;
    host->object_filters = saved.object_filters;
    if (services.camera) *services.camera = projection;
    if (services.camera2d) *services.camera2d = plane;
  };

  struct Scope {
    decltype(restore)& action;

    ~Scope() { action(); }
  } scope{restore};

  render();
}

auto Device::clear_render_target() -> void {
  if (auto* graphics = services.graphics) {
    auto const surface{target && target->data ? target->data->asset() : nullptr};
    auto const w{surface ? static_cast<int>(surface->pixels.width) : graphics->width};
    auto const h{surface ? static_cast<int>(surface->pixels.height) : graphics->height};
    graphics->clear_area({0, 0, w, h});
  }
}

auto Device::draw(
  session::VertexStream        stream,
  runtime::TextureEntry const* entry,
  Effect const&                effect,
  runtime::VertexContext       context
) -> void {
  auto* graphics = services.graphics;
  if (!graphics) return;
  // An object may reuse the active layer effect with different per-draw constants.
  engine::graphics::ShaderBinding previous;
  if (effect) {
    previous = std::move(graphics->binding);
    if (!effect->bind(*graphics, effect->effect, 0, context)) runtime::ShaderHost::unbind(*graphics);
  }
  constexpr unsigned linear_filter = 10;
  stream.linear                    = graphics->filter == linear_filter;
  graphics->submit_draw(stream, entry, [this](session::VertexStream vertices) {
    if (observe) observe(vertices);
  });
  if (effect) graphics->binding = std::move(previous);
}

Label::Label() {
  options.font.height  = 20;
  options.font.family  = L"MS Gothic";
  options.font.weight  = 400;
  options.font.charset = 1;
  options.font.top = options.font.bottom = options.font.edge = 0xffffffffu;
  options.font.thickness                                     = 0;
}

auto Label::set_font_type(std::string_view name) -> void {
  auto const wide      = io::wide_path(name).substr(0, 31);
  options.font.family  = wide;
  auto const is_jp_tag = [](std::string_view family) noexcept {
    return family.contains("ゴシック") || family.contains("明朝") || family.contains("メイリオ");
  };
  bool const shift_jis = is_jp_tag(name) || ranges::any_of(wide, [](wchar_t ch) noexcept {
    return (ch >= 0x3040 && ch <= 0x30ff) || (ch >= 0xff01 && ch <= 0xff5e);
  });
  constexpr std::uint8_t default_charset  = 1;
  constexpr std::uint8_t shiftjis_charset = 128;
  options.font.charset                    = shift_jis ? shiftjis_charset : default_charset;
}
}  // namespace engine::dx
