export module dnc.engine.runtime.drawables;
import std;
export import dnc.engine.runtime.text_host;
export import dnc.engine.runtime.mesh_host;
export import dnc.engine.runtime.host;
export import dnc.engine.runtime.client;
export import dnc.engine.platform.input_map;
export import dnc.engine.callback;
import dnc.engine.math;
import dnc.engine.runtime.sound;
import dnc.engine.script.dx_objects;

export namespace engine::dx {
struct Device;

struct Rectangle {
  int left{}, top{}, right{}, bottom{};
};
enum class ImageRequest : std::uint8_t { file, background, target, named, canonical };

struct Texture {
  Device*             device{};
  runtime::TextureRef data;

  [[nodiscard]] auto SharedData() const -> runtime::TextureRef { return data; }

  [[nodiscard]] int GetWidth() const { return data ? data->GetWidth() : 0; }

  [[nodiscard]] int GetHeight() const { return data ? data->GetHeight() : 0; }

  [[nodiscard]] session::Extent extent() const { return {GetWidth(), GetHeight()}; }

  bool request(std::wstring const&, ImageRequest);

  bool CreateFromFile(std::wstring const& path) { return request(path, ImageRequest::file); }

  bool CreateFromFileInLoadThread(std::wstring const& path) { return request(path, ImageRequest::background); }

  bool CreateRenderTarget(std::wstring const& name) { return request(name, ImageRequest::target); }
};

using Image = std::shared_ptr<Texture>;

struct Shader: runtime::ShaderHost {
  Device*                             device{};
  std::shared_ptr<preload::GpuEffect> effect;
  bool                                CreateFromFile(std::wstring const&);
  void                                Begin(int pass = 0);
  void                                End();

  void SetTechnique(std::string name) { technique(std::move(name)); }

  void SetTexture(std::string name, Image const& image) { texture(std::move(name), image ? image->data : nullptr); }

  void SetFloat(std::string key, float value) { set(std::move(key), value); }

  void SetMatrix(std::string key, math::Mat4 const& value) { set(std::move(key), value); }

  void SetMatrixArray(std::string key, std::vector<math::Mat4> const& value) { set(std::move(key), value); }

  void SetVector(std::string key, math::Vec4 value) { set(std::move(key), value); }

  void SetFloatArray(std::string key, std::vector<float> const& value) { set(std::move(key), value); }
};

using Effect = std::shared_ptr<Shader>;

struct Mesh: runtime::MeshInstance {
  Device*      device{};
  bool         skinned{};
  std::wstring path_;
  Effect       shader_, skin;
  bool         CreateFromFile(std::wstring const&);
};

struct Camera {
  session::Camera3D* projection{};
  session::Camera2D* plane{};

  [[nodiscard]] math::Vec2 TransformCoordinateTo2D(math::Vec3 p) const {
    return projection ? projection->project(p) : math::Vec2{};
  }

  void Reset() {
    if (plane && projection) plane->reset(projection->screen);
  }
};

struct TextGeometry {
  text::TextInfo     info;
  runtime::TextBatch batch;
};

struct Device {
  std::optional<Callback<int(std::wstring_view)>>                                        units;
  runtime::Services                                                                      services{};
  runtime::ClientServices                                                                client{};
  Camera                                                                                 camera{};
  Image                                                                                  target;
  shader::PassStack<Shader*>                                                             passes;
  std::optional<Callback<runtime::TextureRef(std::wstring const&, ImageRequest)>>        image;
  std::optional<Callback<runtime::Player(std::wstring const&, bool)>>                    sound;
  std::optional<Callback<bool(Mesh&, std::wstring const&)>>                              model;
  std::optional<Callback<bool(Shader&, std::wstring const&)>>                            program;
  std::optional<Callback<std::wstring()>>                                                last_error;
  std::optional<Callback<bool(std::wstring const&)>>                                     font;
  std::optional<Callback<TextGeometry(std::wstring const&, text::LayoutOptions const&)>> layout;
  std::optional<Callback<input::VirtualKey*(int)>>                                       key;
  std::optional<Callback<math::Vec2()>>                                                  mouse;
  std::optional<Callback<void(Texture*, std::wstring const&, Rectangle const&)>>         save;
  std::optional<Callback<void(session::VertexStream)>>                                   observe;
  std::optional<Callback<void(std::wstring const&)>>                                     failure;
  std::optional<Callback<void(Image const&)>>                                            select;

  [[nodiscard]] runtime::TextureRef AcquireCanonical(std::wstring const& path) const {
    return image ? (*image)(path, ImageRequest::canonical) : nullptr;
  }

  [[nodiscard]] auto Version() const noexcept -> std::uint64_t {
    return services.textures ? services.textures->version() : 0;
  }

  [[nodiscard]] auto GetTextureData(std::wstring const& path) const -> runtime::TextureRef {
    return services.textures ? services.textures->find(path) : nullptr;
  }

  [[nodiscard]] Image GetTexture(std::wstring const& path);

  [[nodiscard]] runtime::Player GetPlayer(std::wstring const& path, bool create = false) const {
    return sound ? (*sound)(path, create) : nullptr;
  }

  [[nodiscard]] auto GetLastError() const -> std::wstring { return last_error ? (*last_error)() : std::wstring{}; }

  [[nodiscard]] bool AddFontFromFile(std::wstring const& path) const { return font && (*font)(path); }

  [[nodiscard]] auto GetVirtualKey(int id) const -> input::VirtualKey* { return key ? (*key)(id) : nullptr; }

  [[nodiscard]] int GetVirtualKeyState(int id) const {
    auto* k = GetVirtualKey(id);
    return k ? k->GetKeyState() : 0;
  }

  [[nodiscard]] auto GetMousePosition() const -> math::Vec2 { return mouse ? (*mouse)() : math::Vec2{}; }

  [[nodiscard]] int GetScreenWidth() const { return services.graphics ? services.graphics->width : 0; }

  [[nodiscard]] int GetScreenHeight() const { return services.graphics ? services.graphics->height : 0; }

  [[nodiscard]] bool rendering() const { return services.graphics && services.graphics->active(); }

  [[nodiscard]] bool IsPixelShaderSupported(int major, int minor) const {
    return rendering() && (major < 3 || (major == 3 && minor == 0));
  }

  [[nodiscard]] auto GetCamera() -> Camera* {
    camera = {services.camera, services.camera2d};
    return &camera;
  }

  [[nodiscard]] auto GetCamera2D() -> Camera* { return GetCamera(); }

  [[nodiscard]] Image GetRenderTarget() const { return target; }

  void SetRenderTarget(Image const&);
  void ClearRenderTarget();

  void save_surface(Texture* texture, std::wstring const& path, Rectangle const* rect) {
    if (save && rect) (*save)(texture, path, *rect);
  }

  void draw(session::VertexStream, runtime::TextureEntry const*, Effect const&);
  void activate(Shader*, int);
};

struct Label {
  text::LayoutOptions options{};
  std::wstring        text;
  std::uint32_t       color{0xffffffffu};
  bool                camera{true};
  Label();

  void SetText(std::wstring s) { text = std::move(s); }

  [[nodiscard]] auto GetText() const -> std::wstring const& { return text; }

  void SetFontType(std::wstring_view name);

  void SetFontSize(int size) { options.font.height = size; }

  void SetFontBold(bool value) { options.font.weight = value ? 700 : 400; }

  void SetFontItalic(bool value) { options.font.italic = value; }

  void SetFontUnderLine(bool value) { options.font.underline = value; }

  void SetFontColorTop(std::uint32_t value) { options.font.top = value; }

  void SetFontColorBottom(std::uint32_t value) { options.font.bottom = value; }

  void SetFontBorderWidth(int value) { options.font.thickness = value; }

  void SetFontBorderType(int value) { options.font.border = static_cast<text::Border>(value); }

  void SetFontBorderColor(std::uint32_t value) { options.font.edge = value; }

  void SetVertexColor(std::uint32_t value) { color = value; }

  [[nodiscard]] auto GetVertexColor() const { return color; }

  void SetPermitCamera(bool value) { camera = value; }

  void SetSyntacticAnalysis(bool value) { options.markup = value; }

  void SetMaxWidth(int value) { options.width = value; }

  void SetMaxHeight(int value) { options.height = value; }

  void SetLinePitch(int value) { options.leading = value; }

  void SetSidePitch(int value) { options.spacing = value; }

  void SetHorizontalAlignment(int value) { options.horizontal = static_cast<text::Align>(value); }

  void SetVerticalAlignment(int value) { options.vertical = static_cast<text::Align>(value); }
};
}  // namespace engine::dx
