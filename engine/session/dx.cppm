export module dnc.engine.session.dx;
import std;
export import dnc.engine.session.entity;
export import dnc.engine.script.client;
import dnc.engine.script.bind;
import dnc.engine.script.dialect;
import dnc.engine.script.vm;
import dnc.engine.script.file;
import dnc.engine.session.render_session;
import dnc.engine.session.render_type;
import dnc.engine.session.input;
import dnc.engine.platform;
import dnc.engine.audio.sound;
import dnc.engine.core.utility;
import dnc.engine.asset.unicode;
import dnc.engine.core.math;
import dnc.engine.sim.world;

export namespace engine::dx {
using script::dx_constant;
using script::NumericBinding;
using script::Parameters;
using script::ScriptString;
using script::ScriptValue;
using script::VirtualMachine;

[[nodiscard]] auto argb(int alpha, int red, int green, int blue) noexcept -> std::uint32_t;
[[nodiscard]] auto square(int n) noexcept -> double;

struct Ports {
  Device*           graphics{};
  Device*           keys{};
  Device*           sounds{};
  Device*           textures{};
  Device*           fonts{};
  Device*           shaders{};
  runtime::Services services{};
};

template<class T>
auto dx_create(Ports const& ports) -> std::shared_ptr<T> {
  auto obj    = std::make_unique<T>();
  obj->device = ports.graphics;
  return obj;
}

template<class T>
T* dx_cast(Ports const&, Object* obj) {
  if (!obj) return nullptr;
  if constexpr (std::same_as<T, Object>) return obj->render_part();
  else if constexpr (std::same_as<T, FileObject>) {
    if (obj->kind != Class::lines && obj->kind != Class::binary) return nullptr;
  } else if constexpr (std::same_as<T, Plane>) {
    if (obj->kind != Class::plane && obj->kind != Class::list) return nullptr;
  } else {
    constexpr Class tag = [] {
      if constexpr (std::same_as<T, List>) return Class::list;
      else if constexpr (std::same_as<T, Billboard>) return Class::billboard;
      else if constexpr (std::same_as<T, Trail>) return Class::trail;
      else if constexpr (std::same_as<T, Model>) return Class::mesh;
      else if constexpr (std::same_as<T, Text>) return Class::label;
      else if constexpr (std::same_as<T, Sound>) return Class::sound;
      else if constexpr (std::same_as<T, Lines>) return Class::lines;
      else if constexpr (std::same_as<T, Binary>) return Class::binary;
      else static_assert(false, "unmapped DX class");
    }();
    if (obj->kind != tag) return nullptr;
  }
  return static_cast<T*>(obj);
}

[[nodiscard]] auto dx_pointer(Ports const&, auto const& ref) { return ref.get(); }

[[nodiscard]] Image                 dx_texture(Ports const&, runtime::TextureRef);
[[nodiscard]] Effect                dx_shader(Ports const&);
[[nodiscard]] std::shared_ptr<Mesh> dx_mesh(Ports const&, bool);
[[nodiscard]] bool                  dx_directory(Ports const&, std::string const&);
[[nodiscard]] int                   dx_text_width(Ports const&, std::string const&);

// One script owns these maps and runs on one VM thread. Shared assets synchronize in the catalogs.
class DxScript: public runtime::ScriptClientBase {
  friend script::DxAdapter;
  friend void register_dx_bindings(DxScript&);

 public:
  static constexpr int OBJ_INVALID = -1;

  enum DxConstant : int {
    ID_INVALID              = -1,
    OBJ_PRIMITIVE_2D        = 1,
    OBJ_SPRITE_2D           = 2,
    OBJ_SPRITE_LIST_2D      = 3,
    OBJ_PRIMITIVE_3D        = 4,
    OBJ_SPRITE_3D           = 5,
    OBJ_TRAJECTORY_3D       = 6,
    OBJ_SHADER              = 7,
    OBJ_MESH                = 8,
    OBJ_TEXT                = 9,
    OBJ_SOUND               = 10,
    OBJ_FILE_TEXT           = 11,
    OBJ_FILE_BINARY         = 12,
    BLEND_NONE              = 0,
    BLEND_ALPHA             = 1,
    BLEND_ADD_RGB           = 2,
    BLEND_ADD_ARGB          = 3,
    BLEND_MULTIPLY          = 4,
    BLEND_SUBTRACT          = 5,
    BLEND_SHADOW            = 6,
    BLEND_INV_DESTRGB       = 7,
    CULL_NONE               = 1,
    CULL_CW                 = 2,
    CULL_CCW                = 3,
    PRIMITIVE_POINT_LIST    = 1,
    PRIMITIVE_LINELIST      = 2,
    PRIMITIVE_LINESTRIP     = 3,
    PRIMITIVE_TRIANGLELIST  = 4,
    PRIMITIVE_TRIANGLESTRIP = 5,
    PRIMITIVE_TRIANGLEFAN   = 6,
    BORDER_NONE             = 0,
    BORDER_FULL             = 1,
    BORDER_SHADOW           = 2,
    SOUND_BGM               = 0,
    SOUND_SE                = 1,
    SOUND_VOICE             = 2,
    ALIGNMENT_LEFT          = 0,
    ALIGNMENT_RIGHT         = 1,
    ALIGNMENT_CENTER        = 4,
    CODE_ACP                = 0,
    CODE_UTF8               = 65001,
    CODE_UTF16LE            = 65002,
    CODE_UTF16BE            = 65003,
    ENDIAN_LITTLE           = 0,
    ENDIAN_BIG              = 1,
    KEY_FREE                = 0,
    KEY_PUSH                = 1,
    KEY_PULL                = 2,
    KEY_HOLD                = 3,
    MOUSE_LEFT              = 0,
    MOUSE_RIGHT             = 1,
    MOUSE_MIDDLE            = 2,
    KEY_ESCAPE              = 1,
    KEY_1                   = 2,
    KEY_2                   = 3,
    KEY_3                   = 4,
    KEY_4                   = 5,
    KEY_5                   = 6,
    KEY_6                   = 7,
    KEY_7                   = 8,
    KEY_8                   = 9,
    KEY_9                   = 10,
    KEY_0                   = 11,
    KEY_MINUS               = 12,
    KEY_EQUALS              = 13,
    KEY_BACK                = 14,
    KEY_TAB                 = 15,
    KEY_Q                   = 16,
    KEY_W                   = 17,
    KEY_E                   = 18,
    KEY_R                   = 19,
    KEY_T                   = 20,
    KEY_Y                   = 21,
    KEY_U                   = 22,
    KEY_I                   = 23,
    KEY_O                   = 24,
    KEY_P                   = 25,
    KEY_LBRACKET            = 26,
    KEY_RBRACKET            = 27,
    KEY_RETURN              = 28,
    KEY_LCONTROL            = 29,
    KEY_A                   = 30,
    KEY_S                   = 31,
    KEY_D                   = 32,
    KEY_F                   = 33,
    KEY_G                   = 34,
    KEY_H                   = 35,
    KEY_J                   = 36,
    KEY_K                   = 37,
    KEY_L                   = 38,
    KEY_SEMICOLON           = 39,
    KEY_APOSTROPHE          = 40,
    KEY_GRAVE               = 41,
    KEY_LSHIFT              = 42,
    KEY_BACKSLASH           = 43,
    KEY_Z                   = 44,
    KEY_X                   = 45,
    KEY_C                   = 46,
    KEY_V                   = 47,
    KEY_B                   = 48,
    KEY_N                   = 49,
    KEY_M                   = 50,
    KEY_COMMA               = 51,
    KEY_PERIOD              = 52,
    KEY_SLASH               = 53,
    KEY_RSHIFT              = 54,
    KEY_MULTIPLY            = 55,
    KEY_LMENU               = 56,
    KEY_SPACE               = 57,
    KEY_CAPITAL             = 58,
    KEY_F1                  = 59,
    KEY_F2                  = 60,
    KEY_F3                  = 61,
    KEY_F4                  = 62,
    KEY_F5                  = 63,
    KEY_F6                  = 64,
    KEY_F7                  = 65,
    KEY_F8                  = 66,
    KEY_F9                  = 67,
    KEY_F10                 = 68,
    KEY_NUMLOCK             = 69,
    KEY_SCROLL              = 70,
    KEY_NUMPAD7             = 71,
    KEY_NUMPAD8             = 72,
    KEY_NUMPAD9             = 73,
    KEY_SUBTRACT            = 74,
    KEY_NUMPAD4             = 75,
    KEY_NUMPAD5             = 76,
    KEY_NUMPAD6             = 77,
    KEY_ADD                 = 78,
    KEY_NUMPAD1             = 79,
    KEY_NUMPAD2             = 80,
    KEY_NUMPAD3             = 81,
    KEY_NUMPAD0             = 82,
    KEY_DECIMAL             = 83,
    KEY_F11                 = 87,
    KEY_F12                 = 88,
    KEY_F13                 = 100,
    KEY_F14                 = 101,
    KEY_F15                 = 102,
    KEY_KANA                = 112,
    KEY_CONVERT             = 121,
    KEY_NOCONVERT           = 123,
    KEY_YEN                 = 125,
    KEY_NUMPADEQUALS        = 141,
    KEY_CIRCUMFLEX          = 144,
    KEY_AT                  = 145,
    KEY_COLON               = 146,
    KEY_UNDERLINE           = 147,
    KEY_KANJI               = 148,
    KEY_STOP                = 149,
    KEY_AX                  = 150,
    KEY_UNLABELED           = 151,
    KEY_NUMPADENTER         = 156,
    KEY_RCONTROL            = 157,
    KEY_NUMPADCOMMA         = 179,
    KEY_DIVIDE              = 181,
    KEY_SYSRQ               = 183,
    KEY_RMENU               = 184,
    KEY_PAUSE               = 197,
    KEY_HOME                = 199,
    KEY_UP                  = 200,
    KEY_PRIOR               = 201,
    KEY_LEFT                = 203,
    KEY_RIGHT               = 205,
    KEY_END                 = 207,
    KEY_DOWN                = 208,
    KEY_NEXT                = 209,
    KEY_INSERT              = 210,
    KEY_DELETE              = 211,
    KEY_LWIN                = 219,
    KEY_RWIN                = 220,
    KEY_APPS                = 221,
    KEY_POWER               = 222,
    KEY_SLEEP               = 223,
    COLOR_PERMUTE_RGB [[= script::ScriptConst{"COLOR_PERMUTE_RGB", std::to_underlying(script::Dialect::ph3sx)}]] = 620,
    COLOR_PERMUTE_RGBA [[= script::ScriptConst{"COLOR_PERMUTE_RGBA", std::to_underlying(script::Dialect::ph3sx)}]] = 876,
    FILTER_NONE [[= script::ScriptConst{"FILTER_NONE", std::to_underlying(script::Dialect::ph3sx)}]]               = 0,
    FILTER_ANISOTROPIC [[= script::ScriptConst{"FILTER_ANISOTROPIC", std::to_underlying(script::Dialect::ph3sx)}]] = 3,
    IFF_PNG [[= script::ScriptConst{"IFF_PNG", std::to_underlying(script::Dialect::ph3sx)}]]                       = 3,
    INFO_SAMPLE_RATE [[= script::ScriptConst{"INFO_SAMPLE_RATE", std::to_underlying(script::Dialect::ph3sx)}]]     = 2,
    OBJ_PARTICLE_LIST_2D [[= script::ScriptConst{"OBJ_PARTICLE_LIST_2D", std::to_underlying(script::Dialect::ph3sx)}]] =
      9,
    OBJ_PARTICLE_LIST_3D [[= script::ScriptConst{"OBJ_PARTICLE_LIST_3D", std::to_underlying(script::Dialect::ph3sx)}]] =
      10,
  };

  using ShaderRef                  = Effect;
  using TextureRef                 = Image;
  using Entry                      = std::shared_ptr<Object>;
  using PathProperty               = utility::PathProperty;
  using TextureData                = runtime::TextureEntry;
  using SoundPlayer                = runtime::SoundPlayerState;
  using DxBinaryFileObject         = Binary;
  using DxFileObject               = FileObject;
  using DxMesh                     = Mesh;
  using DxScriptMeshObject         = Model;
  using DxScriptObjectBase         = Object;
  using DxScriptObjectManager      = dx::Objects;
  using DxScriptPrimitiveObject    = Primitive;
  using DxScriptPrimitiveObject2D  = Plane;
  using DxScriptPrimitiveObject3D  = Space;
  using DxScriptRenderObject       = Object;
  using DxScriptShaderObject       = EffectObject;
  using DxScriptSpriteListObject2D = List;
  using DxScriptSpriteObject3D     = Billboard;
  using DxScriptTextObject         = Text;
  using DxScriptTrajectoryObject3D = Trail;
  using DxSoundObject              = Sound;
  using DxTextFileObject           = Lines;
  using RECT                       = Rectangle;
  using RECT_D                     = session::Rect;

  explicit DxScript(runtime::ClientServices const& services = {});
  explicit DxScript(Device& context);
  DxScript(Ports const& adapters);
  ~DxScript();
  DxScript(DxScript const&)            = delete;
  DxScript(DxScript&&)                 = delete;
  DxScript& operator=(DxScript const&) = delete;
  DxScript& operator=(DxScript&&)      = delete;
  void      connect(Device&);

  void set_object_manager(std::shared_ptr<dx::Objects> manager) {
    if (manager) obj_manager_ = std::move(manager);
  }

  [[nodiscard]] auto get_object_manager() const { return obj_manager_; }

  [[nodiscard]] auto& object_table() { return *obj_manager_; }

  void set_max_object(int max) { object_table().set_max_object(max); }

  void set_render_bucket_capacity(int n) { object_table().set_render_bucket_capacity(n); }

  int add_object(Entry const&, bool active = true);

  void set_object_active(int id, bool active) {
    if (id >= 0) object_table().set_object_active(id, active);
  }

  [[nodiscard]] Entry get_object(int id) { return object_table().get_object(id); }

  [[nodiscard]] Object* get_object_pointer(int id) {
    return id < 0 ? nullptr : object_table().get_object_pointer(static_cast<unsigned>(id));
  }

  void delete_object(int id) { object_table().delete_object(id); }

  void clear_object() { object_table().clear_object(); }

  void work_object() { object_table().work_object(); }

  void render_object() { object_table().render_object(); }

  void add_mesh_resource(std::string name, std::shared_ptr<Mesh> mesh) {
    map_mesh_.insert_or_assign(std::move(name), std::move(mesh));
  }

  Ports ports_{};

 protected:
  static constexpr std::size_t k_max_texture_path_cache = 256;

  struct TexturePathEntry {
    std::string               raw;
    std::string               canonical;
    std::uint64_t              script_version{};
    std::uint64_t              manager_version{};
    std::weak_ptr<TextureData> cached;
  };

  std::shared_ptr<dx::Objects>                            obj_manager_ = std::make_unique<dx::Objects>();
  std::map<std::string, Effect>                           shader_cache_;
  std::uint32_t                                           render_color(int id);
  void                                                    set_filter(int id, unsigned slot, int filter);
  ParticleList*                                           particle(int id);
  std::map<std::string, Image>                           map_texture_;
  std::uint64_t                                           sound_failures_{};
  ScriptValue                                             last_texture_key_;
  TexturePathEntry*                                       last_texture_path_{};
  std::uint64_t                                           map_texture_version_{1};
  std::map<std::u32string, TexturePathEntry, std::less<>> texture_paths_;
  std::map<std::string, runtime::Player>                 map_sound_player_;
  std::map<std::string, std::shared_ptr<Mesh>>           map_mesh_;

 public:
  enum class Transform : std::uint8_t { position, angle, scale };

  template<Transform part, auto axis>
  float render_component(int id) {
    auto& manager = object_table();
    float result  = 0;
    if (manager.is_sprite_slot(id)) {
      auto const row     = manager.row_index(id);
      auto&      columns = manager.sprites_;
      if constexpr (part == Transform::position) result = columns.position[row].*axis;
      if constexpr (part == Transform::angle) result = columns.angle[row].*axis;
      if constexpr (part == Transform::scale) result = columns.scale[row].*axis;
    } else if (manager.is_body_slot(id)) {
      auto const row     = manager.row_index(id);
      auto&      columns = manager.body_columns(id);
      if constexpr (part == Transform::position) {
        if constexpr (axis == &math::Vec3::z) result = columns.z[row];
        else result = float(manager.body_axis_ref(id, axis == &math::Vec3::y));
      }
      if constexpr (part == Transform::angle) result = columns.angle[row].*axis;
      if constexpr (part == Transform::scale) result = columns.scale[row].*axis;
    } else if (auto* obj = manager.render_at(id)) {
      if constexpr (part == Transform::position) result = obj->get_position().*axis;
      if constexpr (part == Transform::angle) result = obj->angle_value().*axis;
      if constexpr (part == Transform::scale) result = obj->get_scale().*axis;
    }
    return result;
  }

  float Func_ObjRender_GetX(int id);

  float Func_ObjRender_GetY(int id);

  float Func_ObjRender_GetZ(int id);

  float Func_ObjRender_GetAngleX(int id);

  float Func_ObjRender_GetAngleY(int id);

  float Func_ObjRender_GetAngleZ(int id);

  float Func_ObjRender_GetScaleX(int id);

  float Func_ObjRender_GetScaleY(int id);

  float Func_ObjRender_GetScaleZ(int id);

  void clear_resources();

  Image find_texture(std::string const& name);

  bool Func_InstallFont(std::string const& path);

  bool Func_LoadSound(std::string path);

  void Func_RemoveSound(std::string path);

  struct PlayBGMArgs {
    using Signature = Parameters<std::string, double, double>;
    std::string path{};
    double       loop_begin_frame{};
    double       loop_end_frame{};
  };

  void Func_PlayBGM(PlayBGMArgs params);

  void Func_PlaySE(std::string path);

  void Func_StopSound(std::string path);

  double Func_GetKeyState(int key);

  double Func_GetMouseX();

  double Func_GetMouseY();

  double Func_GetMouseMoveZ();

  double Func_GetMouseState(double button);

  double Func_GetVirtualKeyState(double key);

  void Func_SetVirtualKeyState(double key, double input_state);

  int Func_GetScreenWidth();

  int Func_GetScreenHeight();

  bool Func_LoadTexture(std::string path);

  bool Func_LoadTextureInLoadThread(std::string path);

  void Func_RemoveTexture(std::string path);

  double Func_GetTextureWidth(std::string path);

  double Func_GetTextureHeight(std::string path);

  void Func_SetFogEnable(bool b_enable);

  void Func_SetFogParam(double start, double end, int r, int g, int b);

  bool Func_CreateRenderTarget(std::string const& name);

  void Func_SetRenderTarget(std::string const& name);

  std::string Func_GetTransitionRenderTargetName();

  struct SaveRenderedTextureA1Args {
    using Signature = Parameters<std::string, std::string>;
    std::string name_texture{};
    std::string path{};
  };

  void Func_SaveRenderedTextureA1(SaveRenderedTextureA1Args params);

  struct SaveRenderedTextureA2Args {
    using Signature = Parameters<std::string, std::string, int, int, int, int>;
    std::string name_texture{};
    std::string path{};
    int          rc_left{};
    int          rc_top{};
    int          rc_right{};
    int          rc_bottom{};
  };

  void Func_SaveRenderedTextureA2(SaveRenderedTextureA2Args params);

  struct IsPixelShaderSupportedArgs {
    using Signature = Parameters<double, double>;
    double major_version{};
    double minor_version{};
  };

  bool Func_IsPixelShaderSupported(IsPixelShaderSupportedArgs params);

  struct SetShaderArgs {
    using Signature = Parameters<int, double, double>;
    int    id{};
    double min{};
    double max{};
  };

  void Func_SetShader(SetShaderArgs params);

  void Func_SetShaderI(int id, double first, double last);

  void Func_ResetShader(double min, double max);

  void Func_ResetShaderI(double first, double last);

  void Func_SetCameraFocusX(double setting);

  void Func_SetCameraFocusY(double setting);

  void Func_SetCameraFocusZ(double setting);

  struct SetCameraFocusXYZArgs {
    using Signature = Parameters<float, float, float>;
    float x{};
    float y{};
    float z{};
  };

  void Func_SetCameraFocusXYZ(SetCameraFocusXYZArgs params);

  void Func_SetCameraRadius(double setting);

  void Func_SetCameraAzimuthAngle(double setting);

  void Func_SetCameraElevationAngle(double setting);

  void Func_SetCameraYaw(double setting);

  void Func_SetCameraPitch(double setting);

  void Func_SetCameraRoll(double setting);

  double Func_GetCameraX();

  double Func_GetCameraY();

  double Func_GetCameraZ();

  double Func_GetCameraFocusX();

  double Func_GetCameraFocusY();

  double Func_GetCameraFocusZ();

  double Func_GetCameraRadius();

  double Func_GetCameraAzimuthAngle();

  double Func_GetCameraElevationAngle();

  double Func_GetCameraYaw();

  double Func_GetCameraPitch();

  double Func_GetCameraRoll();

  void Func_SetCameraPerspectiveClip(double clip_near, double clip_far);

  void Func_Set2DCameraFocusX(double setting);

  void Func_Set2DCameraFocusY(double setting);

  void Func_Set2DCameraAngleZ(double setting);

  void Func_Set2DCameraRatio(double setting);

  void Func_Set2DCameraRatioX(double setting);

  void Func_Set2DCameraRatioY(double setting);

  void Func_Reset2DCamera();

  double Func_Get2DCameraX();

  double Func_Get2DCameraY();

  double Func_Get2DCameraAngleZ();

  double Func_Get2DCameraRatio();

  double Func_Get2DCameraRatioX();

  double Func_Get2DCameraRatioY();

  double Func_GetObjectDistance(int id1, int id2);

  std::vector<double> Func_GetObject2dPosition(int id);

  std::vector<double> Func_Get2dPosition(double px, double py, double pz);

  void Func_Obj_Delete(int id);

  [[= script::ScriptFn{"Obj_Create", false, NumericBinding::none, std::to_underlying(script::Dialect::ph3sx)}]] auto
    api_Obj_Create_0() -> int;

  [[= script::ScriptFn{"Obj_IsExists", true, NumericBinding::none, std::to_underlying(script::Dialect::ph3sx)}]] auto
    api_Obj_IsExists_1(int id) -> bool;

  [[= script::ScriptFn{"GetMonitorWidth", true, NumericBinding::none, std::to_underlying(script::Dialect::ph3sx)}]] auto
    api_GetMonitorWidth_0() -> int;

  [[= script::ScriptFn{
    "GetMonitorHeight",
    true,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_GetMonitorHeight_0() -> int;

  [[= script::ScriptFn{
    "IsLoadThreadLoading",
    true,
    NumericBinding::none,
    std::to_underlying(script::Dialect::zlabel)
  }]] auto api_IsLoadThreadLoading_0() -> bool;

  [[= script::ScriptFn{"MatrixMultiply", false, NumericBinding::none, std::to_underlying(script::Dialect::ph3sx)}]] auto
    api_MatrixMultiply_2(ScriptValue const& a, ScriptValue const& b) -> std::vector<double>;

  [[= script::ScriptFn{
    "SetFullscreenDisplayMatrix",
    false,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_SetFullscreenDisplayMatrix_1(ScriptValue const& mat) -> void;

  [[= script::ScriptFn{"ColorHSVtoRGB", false, NumericBinding::none, std::to_underlying(script::Dialect::ph3sx)}]] auto
    api_ColorHSVtoRGB_3(double h, double s, double v) -> ScriptValue;

  [[= script::ScriptFn{
    "ColorHSVtoHexRGB",
    false,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ColorHSVtoHexRGB_3(double h, double s, double v) -> std::int64_t;

  [[= script::ScriptFn{"ColorHexToARGB", false, NumericBinding::none, std::to_underlying(script::Dialect::ph3sx)}]] auto
    api_ColorHexToARGB_1(std::int64_t color) -> ScriptValue;

  [[= script::ScriptFn{"ColorHexToARGB", false, NumericBinding::none, std::to_underlying(script::Dialect::ph3sx)}]] auto
    api_ColorHexToARGB_2(std::int64_t color, int permute) -> ScriptValue;

  [[= script::ScriptFn{"ColorARGBToHex", false, NumericBinding::none, std::to_underlying(script::Dialect::ph3sx)}]] auto
    api_ColorARGBToHex_1(ScriptValue const& values) -> std::int64_t;

  [[= script::ScriptFn{"ColorARGBToHex", false, NumericBinding::none, std::to_underlying(script::Dialect::ph3sx)}]] auto
    api_ColorARGBToHex_4(int a, int r, int g, int b) -> std::int64_t;

  [[= script::ScriptFn{
    "CreateRenderTargetEx",
    false,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_CreateRenderTargetEx_3(std::string_view name, int width, int height) -> bool;

  [[= script::ScriptFn{
    "ClearRenderTargetA1",
    false,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ClearRenderTargetA1_1(std::string_view name) -> bool;

  [[= script::ScriptFn{"LoadShader", false, NumericBinding::none, std::to_underlying(script::Dialect::ph3sx)}]] auto
    api_LoadShader_1(std::string_view path) -> bool;

  [[= script::ScriptFn{
    "ObjRender_GetAlpha",
    true,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjRender_GetAlpha_1(int id) -> int;

  [[= script::ScriptFn{
    "ObjRender_GetColorHex",
    true,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjRender_GetColorHex_1(int id) -> std::int64_t;

  [[= script::ScriptFn{
    "ObjRender_GetPosition",
    false,
    NumericBinding::none,
    std::to_underlying(script::Dialect::zlabel)
  }]] auto api_ObjRender_GetPosition_1(int id) -> std::vector<double>;

  [[= script::ScriptFn{
    "ObjRender_SetRenderTarget",
    false,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjRender_SetRenderTarget_2(int id, std::string_view name) -> void;

  [[= script::ScriptFn{
    "ObjRender_SetTextureFilterMin",
    false,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjRender_SetTextureFilterMin_2(int id, int filter) -> void;

  [[= script::ScriptFn{
    "ObjRender_SetTextureFilterMag",
    false,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjRender_SetTextureFilterMag_2(int id, int filter) -> void;

  [[= script::ScriptFn{
    "ObjRender_SetTextureFilterMip",
    false,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjRender_SetTextureFilterMip_2(int id, int filter) -> void;

  [[= script::ScriptFn{
    "ObjRender_SetVertexShaderRenderingMode",
    false,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjRender_SetVertexShaderRenderingMode_2(int id, bool enable) -> void;

  [[= script::ScriptFn{
    "ObjPrim_SetVertexColorHSV",
    true,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjPrim_SetVertexColorHSV_5(int id, int index, double h, double s, double v) -> void;

  [[= script::ScriptFn{
    "ObjPrim_SetVertexIndex",
    false,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjPrim_SetVertexIndex_2(int id, ScriptValue const& values) -> void;

  [[= script::ScriptFn{
    "ObjSpriteList2D_SetAutoClearVertexCount",
    true,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjSpriteList2D_SetAutoClearVertexCount_2(int id, bool enable) -> void;

  [[= script::ScriptFn{
    "ObjText_SetFontCharacterSet",
    false,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjText_SetFontCharacterSet_2(int id, int charset) -> void;

  [[= script::ScriptFn{
    "ObjSound_GetInfo",
    false,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjSound_GetInfo_2(int id, int info) -> ScriptValue;

  [[= script::ScriptFn{
    "ObjSound_SeekSampleCount",
    false,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjSound_SeekSampleCount_2(int id, std::int64_t sample) -> void;

  [[= script::ScriptFn{
    "ObjSound_SetFrequency",
    false,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjSound_SetFrequency_2(int id, double frequency) -> void;

  [[= script::ScriptFn{
    "ObjSound_SetResumeEnable",
    false,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjSound_SetResumeEnable_2(int id, bool enable) -> void;

  [[= script::ScriptFn{
    "ObjParticleList_Create",
    false,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjParticleList_Create_1(int type) -> int;

  [[= script::ScriptFn{
    "ObjParticleList_AddInstance",
    false,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjParticleList_AddInstance_1(int id) -> void;

  [[= script::ScriptFn{
    "ObjParticleList_SetPosition",
    false,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjParticleList_SetPosition_4(int id, double x, double y, double z) -> void;

  [[= script::ScriptFn{
    "ObjParticleList_SetScale",
    false,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjParticleList_SetScale_2(int id, double s) -> void;

  [[= script::ScriptFn{
    "ObjParticleList_SetScale",
    false,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjParticleList_SetScale_4(int id, double x, double y, double z) -> void;

  [[= script::ScriptFn{
    "ObjParticleList_SetAngle",
    false,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjParticleList_SetAngle_4(int id, double x, double y, double z) -> void;

  [[= script::ScriptFn{
    "ObjParticleList_SetColor",
    false,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjParticleList_SetColor_2(int id, std::int64_t color) -> void;

  [[= script::ScriptFn{
    "ObjParticleList_SetColor",
    false,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjParticleList_SetColor_4(int id, int r, int g, int b) -> void;

  [[= script::ScriptFn{
    "ObjParticleList_SetAlpha",
    false,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjParticleList_SetAlpha_2(int id, int alpha) -> void;

  [[= script::ScriptFn{
    "ObjParticleList_SetExtraData",
    false,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjParticleList_SetExtraData_4(int id, double x, double y, double z) -> void;

  [[= script::ScriptFn{
    "IsIntersected_Point_Circle",
    true,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_IsIntersected_Point_Circle_5(double x, double y, double cx, double cy, double r) -> bool;

  [[= script::ScriptFn{
    "IsIntersected_Point_Ellipse",
    true,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_IsIntersected_Point_Ellipse_6(double x, double y, double cx, double cy, double rx, double ry) -> bool;

  [[= script::ScriptFn{
    "GetObjectDeltaAngle",
    true,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_GetObjectDeltaAngle_2(int a, int b) -> double;

  [[= script::ScriptFn{"Obj_GetValueI", true, NumericBinding::none, std::to_underlying(script::Dialect::ph3sx)}]] auto
    api_Obj_GetValueI_2(int id, std::int64_t key) -> ScriptValue;

  [[= script::ScriptFn{"Obj_GetValueI", true, NumericBinding::none, std::to_underlying(script::Dialect::ph3sx)}]] auto
    api_Obj_GetValueI_3(int id, std::int64_t key, ScriptValue const& fallback) -> ScriptValue;

  [[= script::ScriptFn{"Obj_GetValueDI", true, NumericBinding::none, std::to_underlying(script::Dialect::ph3sx)}]] auto
    api_Obj_GetValueDI_3(int id, std::int64_t key, ScriptValue const& fallback) -> ScriptValue;

  [[= script::ScriptFn{"Obj_SetValueI", true, NumericBinding::none, std::to_underlying(script::Dialect::ph3sx)}]] auto
    api_Obj_SetValueI_3(int id, std::int64_t key, ScriptValue const& data) -> void;

  [[= script::ScriptFn{
    "Obj_IsValueExistsI",
    true,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_Obj_IsValueExistsI_2(int id, std::int64_t key) -> bool;

  [[= script::ScriptFn{
    "ObjShader_GetFloatArray",
    false,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjShader_GetFloatArray_2(int id, std::string_view name) -> std::vector<double>;

  [[= script::ScriptFn{
    "SaveRenderedTextureA3",
    false,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto
    api_SaveRenderedTextureA3_7(std::string_view name, std::string_view path, int l, int t, int r, int b, int format)
      -> bool;

  [[= script::ScriptFn{
    "ObjParticleList_SetAngleX",
    true,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjParticleList_SetAngleX_2(int id, double value) -> void;

  [[= script::ScriptFn{
    "ObjParticleList_SetAngleY",
    true,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjParticleList_SetAngleY_2(int id, double value) -> void;

  [[= script::ScriptFn{
    "ObjParticleList_SetAngleZ",
    true,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjParticleList_SetAngleZ_2(int id, double value) -> void;

  [[= script::ScriptFn{
    "ObjParticleList_SetScaleX",
    true,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjParticleList_SetScaleX_2(int id, double value) -> void;

  [[= script::ScriptFn{
    "ObjParticleList_SetScaleY",
    true,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjParticleList_SetScaleY_2(int id, double value) -> void;

  [[= script::ScriptFn{
    "ObjRender_SetScaleXYZ",
    true,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjRender_SetScaleXYZ_2(int id, double scale) -> void;

  [[= script::ScriptFn{
    "ObjRender_SetColor",
    true,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjRender_SetColor_2(int id, std::int64_t color) -> void;

  [[= script::ScriptFn{
    "ObjPrim_SetVertexColor",
    true,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjPrim_SetVertexColor_3(int id, int index, std::int64_t color) -> void;

  [[= script::ScriptFn{
    "ObjText_SetFontColorTop",
    true,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjText_SetFontColorTop_2(int id, std::int64_t color) -> void;

  [[= script::ScriptFn{
    "ObjText_SetFontColorBottom",
    true,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjText_SetFontColorBottom_2(int id, std::int64_t color) -> void;

  [[= script::ScriptFn{
    "ObjText_SetFontBorderColor",
    true,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjText_SetFontBorderColor_2(int id, std::int64_t color) -> void;

  [[= script::ScriptFn{"SetFogParam", true, NumericBinding::none, std::to_underlying(script::Dialect::ph3sx)}]] auto
    api_SetFogParam_3(double start, double end, std::int64_t color) -> void;

  [[= script::ScriptFn{
    "ObjSprite2D_SetSourceRect",
    true,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjSprite2D_SetSourceRect_2(int id, ScriptValue const& rect) -> void;

  [[= script::ScriptFn{
    "ObjSprite2D_SetDestRect",
    true,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjSprite2D_SetDestRect_2(int id, ScriptValue const& rect) -> void;

  [[= script::ScriptFn{
    "ObjSpriteList2D_SetSourceRect",
    true,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjSpriteList2D_SetSourceRect_2(int id, ScriptValue const& rect) -> void;

  [[= script::ScriptFn{
    "ObjSpriteList2D_SetDestRect",
    true,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjSpriteList2D_SetDestRect_2(int id, ScriptValue const& rect) -> void;

  [[= script::ScriptFn{
    "ObjSprite3D_SetSourceRect",
    true,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjSprite3D_SetSourceRect_2(int id, ScriptValue const& rect) -> void;

  [[= script::ScriptFn{
    "ObjSprite3D_SetDestRect",
    true,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjSprite3D_SetDestRect_2(int id, ScriptValue const& rect) -> void;

  [[= script::ScriptFn{
    "ObjSprite3D_SetSourceDestRect",
    true,
    NumericBinding::none,
    std::to_underlying(script::Dialect::ph3sx)
  }]] auto api_ObjSprite3D_SetSourceDestRect_2(int id, ScriptValue const& rect) -> void;

  bool Func_Obj_IsDeleted(int id);

  void Func_Obj_SetVisible(int id, bool visible);

  bool Func_Obj_IsVisible(int id);

  struct Obj_SetRenderPriorityArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double priority{};
  };

  void Func_Obj_SetRenderPriority(Obj_SetRenderPriorityArgs params);

  struct Obj_SetRenderPriorityIArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double priority{};
  };

  void Func_Obj_SetRenderPriorityI(Obj_SetRenderPriorityIArgs params);

  double Func_Obj_GetRenderPriority(int id);

  double Func_Obj_GetRenderPriorityI(int id);

  enum class PropertyOp : std::uint8_t { read, fallback, write, erase, exists };

  ScriptValue Func_Obj_GetValue(VirtualMachine& vm, int id, ScriptValue const& key);

  ScriptValue Func_Obj_GetValueD(VirtualMachine& vm, int id, ScriptValue const& key, ScriptValue const& data);

  void Func_Obj_SetValue(VirtualMachine& vm, int id, ScriptValue const& key, ScriptValue const& data);

  void Func_Obj_DeleteValue(VirtualMachine& vm, int id, ScriptValue const& key);

  ScriptValue Func_Obj_IsValueExists(VirtualMachine& vm, int id, ScriptValue const& key);

  double Func_Obj_GetType(int id);

  void Func_ObjRender_SetX(int id, double setting);

  void Func_ObjRender_SetY(int id, double setting);

  void Func_ObjRender_SetZ(int id, double setting);

  void Func_ObjRender_SetPosition(int id, double x, double y, double z);

  void Func_ObjRender_SetAngleX(int id, double setting);

  void Func_ObjRender_SetAngleY(int id, double setting);

  void Func_ObjRender_SetAngleZ(int id, double setting);

  void Func_ObjRender_SetAngleXYZ(int id, double x, double y, double z);

  void Func_ObjRender_SetScaleX(int id, double setting);

  void Func_ObjRender_SetScaleY(int id, double setting);

  void Func_ObjRender_SetScaleZ(int id, double setting);

  void Func_ObjRender_SetScaleXYZ(int id, double x, double y, double z);

  struct ObjRender_SetColorArgs {
    using Signature = Parameters<int, int, int, int>;
    int id{};
    int red{};
    int green{};
    int blue{};
  };

  void Func_ObjRender_SetColor(ObjRender_SetColorArgs params);

  struct ObjRender_SetColorHSVArgs {
    using Signature = Parameters<int, int, int, int>;
    int id{};
    int hue{};
    int saturation{};
    int brightness{};
  };

  void Func_ObjRender_SetColorHSV(ObjRender_SetColorHSVArgs params);

  struct ObjRender_SetAlphaArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int alpha{};
  };

  void Func_ObjRender_SetAlpha(ObjRender_SetAlphaArgs params);

  struct ObjRender_SetBlendTypeArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int blend{};
  };

  void Func_ObjRender_SetBlendType(ObjRender_SetBlendTypeArgs params);

  void Func_ObjRender_SetZWrite(int id, bool setting);

  void Func_ObjRender_SetZTest(int id, bool setting);

  void Func_ObjRender_SetFogEnable(int id, bool setting);

  void Func_ObjRender_SetCullingMode(int id, bool setting);

  struct ObjRender_SetRalativeObjectArgs {
    using Signature = Parameters<int, int, std::string>;
    int          id{};
    int          id_relative{};
    std::string name_bone{};
  };

  void Func_ObjRender_SetRalativeObject(ObjRender_SetRalativeObjectArgs const& params);

  void Func_ObjRender_SetPermitCamera(int id, bool b_enable);

  double Func_ObjRender_GetBlendType(int id);

  int Func_ObjShader_Create();

  bool Func_ObjShader_SetShaderF(int id, std::string path);

  bool Func_ObjShader_SetShaderO(int id1, int id2);

  void Func_ObjShader_ResetShader(int id);

  void Func_ObjShader_SetTechnique(int id, std::string const& technique);

  void Func_ObjShader_SetMatrix(int id, std::string const& parameter, ScriptValue const& matrix_arg);

  void Func_ObjShader_SetMatrixArray(int id, std::string const& parameter, ScriptValue const& matrices);

  struct ObjShader_SetVectorArgs {
    using Signature = Parameters<int, std::string, double, double, double, double>;
    int          id{};
    std::string parameter{};
    double       x{};
    double       y{};
    double       z{};
    double       w{};
  };

  void Func_ObjShader_SetVector(ObjShader_SetVectorArgs const& params);

  void Func_ObjShader_SetFloat(int id, std::string const& parameter, float v_value);

  void Func_ObjShader_SetFloatArray(int id, std::string const& parameter, ScriptValue const& values);

  struct ObjShader_SetTextureArgs {
    using Signature = Parameters<int, std::string, std::string>;
    int          id{};
    std::string parameter{};
    std::string path{};
  };

  void Func_ObjShader_SetTexture(ObjShader_SetTextureArgs params);

  int Func_ObjPrimitive_Create(int type);

  struct ObjPrimitive_SetPrimitiveTypeArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int primitive{};
  };

  void Func_ObjPrimitive_SetPrimitiveType(ObjPrimitive_SetPrimitiveTypeArgs params);

  struct ObjPrimitive_SetVertexCountArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int count{};
  };

  void Func_ObjPrimitive_SetVertexCount(ObjPrimitive_SetVertexCountArgs params);

  void Func_ObjPrimitive_SetTexture(int id, ScriptValue const& path);

  int Func_ObjPrimitive_GetVertexCount(int id);

  struct ObjPrimitive_SetVertexPositionArgs {
    using Signature = Parameters<int, int, double, double, double>;
    int    id{};
    int    index{};
    double x{};
    double y{};
    double z{};
  };

  void Func_ObjPrimitive_SetVertexPosition(ObjPrimitive_SetVertexPositionArgs params);

  struct ObjPrimitive_SetVertexUVArgs {
    using Signature = Parameters<int, int, double, double>;
    int    id{};
    int    index{};
    double u{};
    double v{};
  };

  void Func_ObjPrimitive_SetVertexUV(ObjPrimitive_SetVertexUVArgs params);

  struct ObjPrimitive_SetVertexUVTArgs {
    using Signature = Parameters<int, int, double, double>;
    int    id{};
    int    index{};
    double u{};
    double v{};
  };

  void Func_ObjPrimitive_SetVertexUVT(ObjPrimitive_SetVertexUVTArgs params);

  struct ObjPrimitive_SetVertexColorArgs {
    using Signature = Parameters<int, int, int, int, int>;
    int id{};
    int index{};
    int red{};
    int green{};
    int blue{};
  };

  void Func_ObjPrimitive_SetVertexColor(ObjPrimitive_SetVertexColorArgs params);

  struct ObjPrimitive_SetVertexAlphaArgs {
    using Signature = Parameters<int, int, int>;
    int id{};
    int index{};
    int alpha{};
  };

  void Func_ObjPrimitive_SetVertexAlpha(ObjPrimitive_SetVertexAlphaArgs params);

  struct ObjPrimitive_GetVertexPositionArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int index{};
  };

  std::vector<double> Func_ObjPrimitive_GetVertexPosition(ObjPrimitive_GetVertexPositionArgs params);

  struct ObjSprite2D_SetSourceRectArgs {
    using Signature = Parameters<int, double, double, double, double>;
    int    id{};
    double left{};
    double top{};
    double right{};
    double bottom{};
  };

  void Func_ObjSprite2D_SetSourceRect(ObjSprite2D_SetSourceRectArgs params);

  struct ObjSprite2D_SetDestRectArgs {
    using Signature = Parameters<int, double, double, double, double>;
    int    id{};
    double left{};
    double top{};
    double right{};
    double bottom{};
  };

  void Func_ObjSprite2D_SetDestRect(ObjSprite2D_SetDestRectArgs params);

  void Func_ObjSprite2D_SetDestCenter(int id);

  struct ObjSpriteList2D_SetSourceRectArgs {
    using Signature = Parameters<int, double, double, double, double>;
    int    id{};
    double left{};
    double top{};
    double right{};
    double bottom{};
  };

  void Func_ObjSpriteList2D_SetSourceRect(ObjSpriteList2D_SetSourceRectArgs params);

  struct ObjSpriteList2D_SetDestRectArgs {
    using Signature = Parameters<int, double, double, double, double>;
    int    id{};
    double left{};
    double top{};
    double right{};
    double bottom{};
  };

  void Func_ObjSpriteList2D_SetDestRect(ObjSpriteList2D_SetDestRectArgs params);

  void Func_ObjSpriteList2D_SetDestCenter(int id);

  void Func_ObjSpriteList2D_AddVertex(int id);

  void Func_ObjSpriteList2D_CloseVertex(int id);

  void Func_ObjSpriteList2D_ClearVertexCount(int id);

  struct ObjSprite3D_SetSourceRectArgs {
    using Signature = Parameters<int, double, double, double, double>;
    int    id{};
    double left{};
    double top{};
    double right{};
    double bottom{};
  };

  void Func_ObjSprite3D_SetSourceRect(ObjSprite3D_SetSourceRectArgs params);

  struct ObjSprite3D_SetDestRectArgs {
    using Signature = Parameters<int, double, double, double, double>;
    int    id{};
    double left{};
    double top{};
    double right{};
    double bottom{};
  };

  void Func_ObjSprite3D_SetDestRect(ObjSprite3D_SetDestRectArgs params);

  struct ObjSprite3D_SetSourceDestRectArgs {
    using Signature = Parameters<int, double, double, double, double>;
    int    id{};
    double left{};
    double top{};
    double right{};
    double bottom{};
  };

  void Func_ObjSprite3D_SetSourceDestRect(ObjSprite3D_SetSourceDestRectArgs params);

  void Func_ObjSprite3D_SetBillboard(int id, bool b_enable);

  struct ObjTrajectory3D_SetInitialPointArgs {
    using Signature = Parameters<int, double, double, double, double, double, double>;
    int    id{};
    double x1{};
    double y1{};
    double z1{};
    double x2{};
    double y2{};
    double z2{};
  };

  void Func_ObjTrajectory3D_SetInitialPoint(ObjTrajectory3D_SetInitialPointArgs params);

  struct ObjTrajectory3D_SetAlphaVariationArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double variation{};
  };

  void Func_ObjTrajectory3D_SetAlphaVariation(ObjTrajectory3D_SetAlphaVariationArgs params);

  struct ObjTrajectory3D_SetComplementCountArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double count{};
  };

  void Func_ObjTrajectory3D_SetComplementCount(ObjTrajectory3D_SetComplementCountArgs params);

  int Func_ObjMesh_Create();

  ScriptValue Func_ObjMesh_Load(VirtualMachine& vm, int id, std::string path);

  struct ObjMesh_SetColorArgs {
    using Signature = Parameters<int, double, double, double>;
    int    id{};
    double red{};
    double green{};
    double blue{};
  };

  void Func_ObjMesh_SetColor(ObjMesh_SetColorArgs params);

  struct ObjMesh_SetAlphaArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double alpha{};
  };

  void Func_ObjMesh_SetAlpha(ObjMesh_SetAlphaArgs params);

  void Func_ObjMesh_SetAnimation(int id, std::string anime, double frame);

  void Func_ObjMesh_SetCoordinate2D(int id, bool b_enable);

  std::string Func_ObjMesh_GetPath(int id);

  int Func_ObjText_Create();

  void Func_ObjText_SetText(int id, std::string wstr);

  void Func_ObjText_SetFontType(int id, std::string const& wstr);

  struct ObjText_SetFontSizeArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int size{};
  };

  void Func_ObjText_SetFontSize(ObjText_SetFontSizeArgs params);

  void Func_ObjText_SetFontBold(int id, bool b_bold);

  struct ObjText_SetFontColorTopArgs {
    using Signature = Parameters<int, int, int, int>;
    int id{};
    int r{};
    int g{};
    int b{};
  };

  void Func_ObjText_SetFontColorTop(ObjText_SetFontColorTopArgs params);

  struct ObjText_SetFontColorBottomArgs {
    using Signature = Parameters<int, int, int, int>;
    int id{};
    int r{};
    int g{};
    int b{};
  };

  void Func_ObjText_SetFontColorBottom(ObjText_SetFontColorBottomArgs params);

  struct ObjText_SetFontBorderWidthArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int width{};
  };

  void Func_ObjText_SetFontBorderWidth(ObjText_SetFontBorderWidthArgs params);

  struct ObjText_SetFontBorderTypeArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int type{};
  };

  void Func_ObjText_SetFontBorderType(ObjText_SetFontBorderTypeArgs params);

  struct ObjText_SetFontBorderColorArgs {
    using Signature = Parameters<int, int, int, int>;
    int id{};
    int r{};
    int g{};
    int b{};
  };

  void Func_ObjText_SetFontBorderColor(ObjText_SetFontBorderColorArgs params);

  struct ObjText_SetMaxWidthArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int width{};
  };

  void Func_ObjText_SetMaxWidth(ObjText_SetMaxWidthArgs params);

  struct ObjText_SetMaxHeightArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int height{};
  };

  void Func_ObjText_SetMaxHeight(ObjText_SetMaxHeightArgs params);

  struct ObjText_SetLinePitchArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int pitch{};
  };

  void Func_ObjText_SetLinePitch(ObjText_SetLinePitchArgs params);

  struct ObjText_SetSidePitchArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int pitch{};
  };

  void Func_ObjText_SetSidePitch(ObjText_SetSidePitchArgs params);

  struct ObjText_SetVertexColorArgs {
    using Signature = Parameters<int, int, int, int, int>;
    int id{};
    int a{};
    int r{};
    int g{};
    int b{};
  };

  void Func_ObjText_SetVertexColor(ObjText_SetVertexColorArgs params);

  struct ObjText_SetTransCenterArgs {
    using Signature = Parameters<int, double, double>;
    int    id{};
    double center_x{};
    double center_y{};
  };

  void Func_ObjText_SetTransCenter(ObjText_SetTransCenterArgs params);

  void Func_ObjText_SetAutoTransCenter(int id, bool b_auto_center);

  struct ObjText_SetHorizontalAlignmentArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int align{};
  };

  void Func_ObjText_SetHorizontalAlignment(ObjText_SetHorizontalAlignmentArgs params);

  void Func_ObjText_SetSyntacticAnalysis(int id, bool b_enable);

  ScriptValue Func_ObjText_GetTextLength(VirtualMachine& vm, int id);

  ScriptValue Func_ObjText_GetTextLengthCU(VirtualMachine& vm, int id);

  ScriptValue Func_ObjText_GetTextLengthCUL(int id);

  ScriptValue Func_ObjText_GetTotalWidth(VirtualMachine& vm, int id);

  ScriptValue Func_ObjText_GetTotalHeight(VirtualMachine& vm, int id);

  int Func_ObjSound_Create();

  ScriptValue Func_ObjSound_Load(VirtualMachine& vm, int id, std::string path);

  void Func_ObjSound_Play(int id);

  void Func_ObjSound_Stop(int id);

  struct ObjSound_SetVolumeRateArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double rate{};
  };

  void Func_ObjSound_SetVolumeRate(ObjSound_SetVolumeRateArgs params);

  struct ObjSound_SetPanRateArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double rate{};
  };

  void Func_ObjSound_SetPanRate(ObjSound_SetPanRateArgs params);

  struct ObjSound_SetFadeArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double fade{};
  };

  void Func_ObjSound_SetFade(ObjSound_SetFadeArgs params);

  void Func_ObjSound_SetLoopEnable(int id, bool b_loop);

  struct ObjSound_SetLoopTimeArgs {
    using Signature = Parameters<int, double, double>;
    int    id{};
    double starting_time{};
    double ending_time{};
  };

  void Func_ObjSound_SetLoopTime(ObjSound_SetLoopTimeArgs params);

  struct ObjSound_SetLoopSampleCountArgs {
    using Signature = Parameters<int, double, double>;
    int    id{};
    double start_sample{};
    double end_sample{};
  };

  void Func_ObjSound_SetLoopSampleCount(ObjSound_SetLoopSampleCountArgs params);

  void Func_ObjSound_SetRestartEnable(int id, bool b_restart);

  struct ObjSound_SetSoundDivisionArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int div{};
  };

  void Func_ObjSound_SetSoundDivision(ObjSound_SetSoundDivisionArgs params);

  ScriptValue Func_ObjSound_IsPlaying(VirtualMachine& vm, int id);

  ScriptValue Func_ObjSound_GetVolumeRate(VirtualMachine& vm, int id);

  int Func_ObjFile_Create(int type);

  bool Func_ObjFile_Open(int id, std::string path);

  bool Func_ObjFile_OpenNW(int id, std::string path);

  ScriptValue Func_ObjFile_Store(VirtualMachine& vm, int id);

  double Func_ObjFile_GetSize(int id);

  double Func_ObjFileT_GetLineCount(int id);

  struct ObjFileT_GetLineTextArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int pos{};
  };

  std::wstring Func_ObjFileT_GetLineText(ObjFileT_GetLineTextArgs params);

  struct ObjFileT_SplitLineTextArgs {
    using Signature = Parameters<VirtualMachine&, int, int, std::wstring>;
    VirtualMachine& vm;
    int             id{};
    int             pos{};
    std::wstring    delimiter{};
  };

  ScriptValue Func_ObjFileT_SplitLineText(ObjFileT_SplitLineTextArgs params);

  void Func_ObjFileT_AddLine(int id, std::wstring const& line);

  void Func_ObjFileT_ClearLine(int id);

  struct ObjFileB_SetByteOrderArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int order{};
  };

  void Func_ObjFileB_SetByteOrder(ObjFileB_SetByteOrderArgs params);

  struct ObjFileB_SetCharacterCodeArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double encoding{};
  };

  void Func_ObjFileB_SetCharacterCode(ObjFileB_SetCharacterCodeArgs params);

  double Func_ObjFileB_GetPointer(int id);

  struct ObjFileB_SeekArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int pos{};
  };

  void Func_ObjFileB_Seek(ObjFileB_SeekArgs params);

  ScriptValue Func_ObjFileB_ReadBoolean(VirtualMachine& vm, int id);

  double Func_ObjFileB_ReadByte(int id);

  double Func_ObjFileB_ReadShort(int id);

  double Func_ObjFileB_ReadInteger(int id);

  double Func_ObjFileB_ReadLong(int id);

  double Func_ObjFileB_ReadFloat(int id);

  double Func_ObjFileB_ReadDouble(int id);

  struct ObjFileB_ReadStringArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int read_size{};
  };

  std::wstring Func_ObjFileB_ReadString(ObjFileB_ReadStringArgs params);
};

[[nodiscard]] auto dx_functions() noexcept -> std::span<script::NativeFunction const>;
void               register_dx_bindings(DxScript&);
}  // namespace engine::dx
