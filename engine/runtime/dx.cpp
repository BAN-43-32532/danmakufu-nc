module dnc.engine.runtime.dx;
import std;
import dnc.engine.vfs;
import dnc.engine.core.utility;
import dnc.engine.script.vm;

namespace engine::dx {
Image dx_texture(Ports const& ports, runtime::TextureRef data) {
  auto result    = std::make_unique<Texture>();
  result->device = ports.textures;
  result->data   = std::move(data);
  return result;
}

Effect dx_shader(Ports const& ports) {
  auto result    = std::make_unique<Shader>();
  result->device = ports.shaders;
  return result;
}

std::shared_ptr<Mesh> dx_mesh(Ports const& ports, bool skinned) {
  auto result     = std::make_unique<Mesh>();
  result->device  = ports.graphics;
  result->skinned = skinned;
  return result;
}

bool dx_directory(Ports const&, std::wstring const& path) {
  auto dir = utility::PathProperty::GetFileDirectory(path);
  return dir.empty() || vfs::create_directories(dir);
}

int dx_text_width(Ports const& ports, std::wstring const& text) {
  if (ports.fonts && ports.fonts->units) return (*ports.fonts->units)(text);
  int count{};
  for (auto c: text) {
    if (count > std::numeric_limits<int>::max() - 2) break;
    count += c < 128 || (c >= 0xff61 && c <= 0xff9f) ? 1 : 2;
  }
  return count;
}

namespace {
constexpr auto entries = DxScript::functions();
static_assert(entries.size() == 222 && script::dx_constants.size() == 175);
}  // namespace

auto dx_functions() noexcept -> std::span<script::NativeFunction const> { return entries; }

DxScript::DxScript(runtime::ClientServices services): ScriptClientBase(services) {
  add_function<entries>();
  add_function<script::dx_constants>();
}

DxScript::DxScript(Device& context): DxScript(context.client) { connect(context); }

void DxScript::connect(Device& context) {
  ports               = {&context, &context, &context, &context, &context, &context, context.services};
  objManager_->device = &context;
}

DxScript::~DxScript() { clear_resources(); }

int DxScript::AddObject(Entry const& obj, bool active) {
  if (!obj) return ID_INVALID;
  obj->idScript_ = idScript_;
  return Objects().AddObject(obj, active);
}
}  // namespace engine::dx
