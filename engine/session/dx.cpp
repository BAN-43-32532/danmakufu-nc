module dnc.engine.session.dx;
import std;
import dnc.engine.core.type;
import dnc.engine.graphics;
import dnc.engine.session.render_session;
import dnc.engine.core.vfs;
import dnc.engine.core.utility;
import dnc.engine.script.vm;

namespace ranges = std::ranges;

namespace engine::dx {
auto argb(int alpha, int red, int green, int blue) noexcept -> std::uint32_t {
  auto channel{[](int value) { return static_cast<unsigned>(ranges::clamp(value, 0, 255)); }};
  return (channel(alpha) << 24) | (channel(red) << 16) | (channel(green) << 8) | channel(blue);
}

auto square(int n) noexcept -> double { return static_cast<double>(n) * n; }

auto dx_texture(Ports const& ports, runtime::TextureRef data) -> Image {
  auto result    = std::make_unique<Texture>();
  result->device = ports.textures;
  result->data   = std::move(data);
  return result;
}

auto dx_shader(Ports const& ports) -> Effect {
  auto result    = std::make_unique<Shader>();
  result->device = ports.shaders;
  return result;
}

auto dx_mesh(Ports const& ports, bool skinned) -> std::shared_ptr<Mesh> {
  auto result     = std::make_unique<Mesh>();
  result->device  = ports.graphics;
  result->skinned = skinned;
  return result;
}

auto dx_directory(Ports const&, std::string const& path) -> bool {
  auto dir = utility::PathProperty::get_file_directory(path);
  return dir.empty() || vfs::create_directories(dir);
}

auto dx_text_width(Ports const& ports, std::string const& text) -> int {
  if (ports.fonts && ports.fonts->units) return ports.fonts->units(text);
  int count{};
  for (auto c: script::to_script_text(text)) {
    if (count > std::numeric_limits<int>::max() - 2) break;
    count += c < 128 || (c >= 0xff61 && c <= 0xff9f) ? 1 : 2;
  }
  return count;
}

DxScript::DxScript(runtime::ClientServices const& services): ScriptClientBase(services) { register_dx_bindings(*this); }

DxScript::DxScript(Device& context): DxScript(context.client) { connect(context); }

DxScript::DxScript(Ports const& adapters): ScriptClientBase(runtime::ClientServices{}), ports_(adapters) {
  register_dx_bindings(*this);
}

auto DxScript::connect(Device& context) -> void {
  ports_               = {&context, &context, &context, &context, &context, &context, context.services};
  obj_manager_->device = &context;
}

// Publish the profile once, before any worker can attach a script to the device.
auto configure_device(Device& context) -> void {
  auto const sx = context.client.dialect && context.client.dialect->semantics.typed_int64;
  if (auto* input = context.services.input)
    input->woo_reset = context.client.dialect && context.client.dialect->active == script::Dialect::ph3_woo;
  if (auto* camera = context.services.camera) camera->sx = sx;
  if (auto* camera = context.services.camera2d) camera->sx = sx;
  if (auto* host = context.services.graphics)
    host->profile = sx ? graphics::blend_profile::ph3sx_separate : graphics::blend_profile::ph3_legacy;
}

DxScript::~DxScript() { clear_resources(); }

auto DxScript::add_object(Entry const& obj, bool active) -> int {
  if (!obj) return ID_INVALID;
  obj->id_script_ = id_script_;
  return object_table().add_object(obj, active);
}
}  // namespace engine::dx
