module dnc.engine.session.entity;
import std;
import dnc.engine.core.directory;
import dnc.engine.core.type;
import dnc.engine.core.math;

namespace engine::dx {
bool Texture::request(std::string const& path, ImageRequest mode) {
  data = device && device->image ? (*device->image)(path, mode) : nullptr;
  return data != nullptr;
}

Image Device::get_texture(std::string const& path) {
  auto ref    = std::make_unique<Texture>();
  ref->device = this;
  if (!ref->request(path, ImageRequest::named)) return {};
  return ref;
}

bool Shader::create_from_file(std::string const& file) {
  if (!device || !device->program || !(*device->program)(*this, file) || !effect) return false;
  path = file;
  if (!effect->program.techniques.empty()) set_technique(effect->program.techniques.front().name);
  return true;
}

bool Mesh::create_from_file(std::string const& path) {
  return device && device->model && (*device->model)(*this, path);
}

void Device::activate(Shader* shader, int pass) {
  if (
    auto* graphics = services.graphics;
    graphics && (!shader || !shader->effect || !shader->bind(*graphics, shader->effect, pass))
  )
    runtime::ShaderHost::unbind(*graphics);
}

void Shader::begin_effect(int pass) {
  if (device)
    device->passes.begin(this, pass, [this](Shader*) { device->activate(nullptr, 0); }, [this](Shader* s, int p) {
      device->activate(s, p);
    });
}

void Shader::end_effect() {
  if (device && !device->passes.end(this, [this](Shader*) { device->activate(nullptr, 0); }, [this](Shader* s, int p) {
    device->activate(s, p);
  }) && device->failure)
    (*device->failure)("EndShader failed");
}

void Device::set_render_target(Image const& image_ref) {
  if (select) {
    (*select)(image_ref);
    target = image_ref;
    return;
  }
  auto* graphics = services.graphics;
  auto  surface  = image_ref && image_ref->data ? image_ref->data->asset() : nullptr;
  if (!graphics || (image_ref && !surface) || !graphics->select_target(surface)) {
    if (failure) (*failure)("Invalid render target");
    return;
  }
  target = image_ref;
  graphics->reset_state(services.camera ? services.camera->view() : math::identity());
}

void Device::clear_render_target() {
  if (auto* graphics = services.graphics) {
    auto const& v = graphics->viewport;
    graphics->clear_area({v.X, v.Y, v.X + v.Width, v.Y + v.Height});
  }
}

void Device::draw(session::VertexStream stream, runtime::TextureEntry const* entry, Effect const& effect) {
  auto* graphics = services.graphics;
  if (!graphics) return;
  if (effect) effect->begin_effect();
  constexpr unsigned linear_filter = 10;
  stream.linear                    = graphics->filter == linear_filter;
  graphics->submit_draw(stream, entry, [this](session::VertexStream vertices) {
    if (observe) (*observe)(vertices);
  });
  if (effect) effect->end_effect();
}

Label::Label() {
  options.font.height  = 20;
  options.font.family  = L"MS Gothic";
  options.font.weight  = 400;
  options.font.charset = 1;
  options.font.top = options.font.bottom = options.font.edge = 0xffffffffu;
  options.font.thickness                                     = 0;
}

void Label::set_font_type(std::string_view name) {
  options.font.family  = io::native_path(name).substr(0, 31);
  options.font.charset = std::ranges::all_of(
                           options.font.family,
                           [](wchar_t c) {
    return c >= 128
        || (c >= L'0' && c <= L'9')
        || (c >= L'A' && c <= L'Z')
        || (c >= L'a' && c <= L'z')
        || c == L' '
        || c == L'-';
  }
                         )
                         ? 1
                         : 128;
}
}  // namespace engine::dx
