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
inline constexpr auto sx_mask = std::to_underlying(script::Dialect::ph3sx);
inline constexpr auto zl_mask = std::to_underlying(script::Dialect::zlabel);
using script::Parameters;
using script::ScriptString;
using script::ScriptValue;
using script::VirtualMachine;

// ph3sx and zlabel number stage objects from 128 and insert ShotPattern
// immediately before Item. Storage and the classic ABI keep their original tags.
[[nodiscard]] constexpr auto extended_stage_type(int classic) noexcept -> int {
  constexpr int player{100}, item{110}, first{128};
  if (classic < player || classic > item) return classic;
  return first + (classic - player) + static_cast<int>(classic == item);
}

[[nodiscard]] auto argb(int alpha, int red, int green, int blue) noexcept -> std::uint32_t;
[[nodiscard]] auto square(int n) noexcept -> double;

auto configure_device(Device& context) -> void;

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
auto dx_cast(Ports const&, Object* obj) -> T* {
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

[[nodiscard]] auto dx_texture(Ports const&, runtime::TextureRef) -> Image;
[[nodiscard]] auto dx_shader(Ports const&) -> Effect;
[[nodiscard]] auto dx_mesh(Ports const&, bool) -> std::shared_ptr<Mesh>;
[[nodiscard]] auto dx_directory(Ports const&, std::string const&) -> bool;
[[nodiscard]] auto dx_text_width(Ports const&, std::string const&) -> int;

// One script owns these maps and runs on one VM thread. Shared assets synchronize in the catalogs.
class DxScript: public runtime::ScriptClientBase {
  friend script::DxAdapter;
  friend auto register_dx_bindings(DxScript&) -> void;

 public:
  static constexpr int OBJ_INVALID = -1;

  enum DxConstant : int {
    ID_INVALID                                                                                            = -1,
    LOOP_FORWARD[[= script::ScriptConst{.dialects = zl_mask}]]                                            = 0,
    LOOP_BACKWARD[[= script::ScriptConst{.dialects = zl_mask}]]                                           = 1,
    LOOP_FORWARD_BACKWARD[[= script::ScriptConst{.dialects = zl_mask}]]                                   = 2,
    LOOP_BACKWARD_FORWARD[[= script::ScriptConst{.dialects = zl_mask}]]                                   = 3,
    OBJ_SPLINE[[= script::ScriptConst{.dialects = zl_mask}]]                                              = 1,
    OBJ_SPRING_MASS_SYSTEM[[= script::ScriptConst{.dialects = zl_mask}]]                                  = 2,
    OBJ_PRIMITIVE_2D                                                                                      = 1,
    OBJ_SPRITE_2D                                                                                         = 2,
    OBJ_SPRITE_LIST_2D                                                                                    = 3,
    OBJ_PRIMITIVE_3D                                                                                      = 4,
    OBJ_SPRITE_3D                                                                                         = 5,
    OBJ_TRAJECTORY_3D                                                                                     = 6,
    OBJ_SHADER                                                                                            = 7,
    OBJ_MESH                                                                                              = 8,
    OBJ_TEXT                                                                                              = 9,
    OBJ_SOUND                                                                                             = 10,
    OBJ_FILE_TEXT                                                                                         = 11,
    OBJ_FILE_BINARY                                                                                       = 12,
    BLEND_NONE                                                                                            = 0,
    BLEND_ALPHA                                                                                           = 1,
    BLEND_ADD_RGB                                                                                         = 2,
    BLEND_ADD_ARGB                                                                                        = 3,
    BLEND_MULTIPLY                                                                                        = 4,
    BLEND_SUBTRACT                                                                                        = 5,
    BLEND_SHADOW                                                                                          = 6,
    BLEND_INV_DESTRGB                                                                                     = 7,
    BLEND_ALPHA_INV[[= script::ScriptConst{.dialects = sx_mask}]]                                         = 8,
    ALIGNMENT_TOP[[= script::ScriptConst{.dialects = sx_mask}]]                                           = 3,
    ALIGNMENT_BOTTOM[[= script::ScriptConst{.dialects = sx_mask}]]                                        = 4,
    COLOR_PERMUTE_A[[= script::ScriptConst{.dialects = sx_mask}]]                                         = 0,
    COLOR_PERMUTE_R[[= script::ScriptConst{.dialects = sx_mask}]]                                         = 64,
    COLOR_PERMUTE_G[[= script::ScriptConst{.dialects = sx_mask}]]                                         = 128,
    COLOR_PERMUTE_B[[= script::ScriptConst{.dialects = sx_mask}]]                                         = 192,
    COLOR_PERMUTE_ARGB[[= script::ScriptConst{.dialects = sx_mask}]]                                      = 0x31b,
    COLOR_PERMUTE_BGR[[= script::ScriptConst{.dialects = sx_mask}]]                                       = 0x2e4,
    COLOR_PERMUTE_BGRA[[= script::ScriptConst{.dialects = sx_mask}]]                                      = 0x3e4,
    FILTER_POINT[[= script::ScriptConst{.dialects = sx_mask}]]                                            = 1,
    FILTER_LINEAR[[= script::ScriptConst{.dialects = sx_mask}]]                                           = 2,
    SX_ALIGNMENT_CENTER[[= script::ScriptConst{.dialects = sx_mask, .name = "ALIGNMENT_CENTER"}]]         = 2,
    SX_OBJ_SHADER[[= script::ScriptConst{.dialects = sx_mask, .name = "OBJ_SHADER"}]]                     = 9,
    SX_OBJ_MESH[[= script::ScriptConst{.dialects = sx_mask, .name = "OBJ_MESH"}]]                         = 10,
    SX_OBJ_TEXT[[= script::ScriptConst{.dialects = sx_mask, .name = "OBJ_TEXT"}]]                         = 11,
    SX_OBJ_SOUND[[= script::ScriptConst{.dialects = sx_mask, .name = "OBJ_SOUND"}]]                       = 12,
    SX_OBJ_FILE_TEXT[[= script::ScriptConst{.dialects = sx_mask, .name = "OBJ_FILE_TEXT"}]]               = 13,
    SX_OBJ_FILE_BINARY[[= script::ScriptConst{.dialects = sx_mask, .name = "OBJ_FILE_BINARY"}]]           = 14,
    CAMERA_NORMAL[[= script::ScriptConst{.dialects = sx_mask}]]                                           = 0,
    CAMERA_LOOKAT[[= script::ScriptConst{.dialects = sx_mask}]]                                           = 1,
    CULL_NONE                                                                                             = 1,
    CULL_CW                                                                                               = 2,
    CULL_CCW                                                                                              = 3,
    PRIMITIVE_POINT_LIST                                                                                  = 1,
    PRIMITIVE_LINELIST                                                                                    = 2,
    PRIMITIVE_LINESTRIP                                                                                   = 3,
    PRIMITIVE_TRIANGLELIST                                                                                = 4,
    PRIMITIVE_TRIANGLESTRIP                                                                               = 5,
    PRIMITIVE_TRIANGLEFAN                                                                                 = 6,
    BORDER_NONE                                                                                           = 0,
    BORDER_FULL                                                                                           = 1,
    BORDER_SHADOW                                                                                         = 2,
    SOUND_BGM                                                                                             = 0,
    SOUND_SE                                                                                              = 1,
    SOUND_VOICE                                                                                           = 2,
    ALIGNMENT_LEFT                                                                                        = 0,
    ALIGNMENT_RIGHT                                                                                       = 1,
    ALIGNMENT_CENTER                                                                                      = 4,
    CODE_ACP                                                                                              = 0,
    CODE_UTF8                                                                                             = 65001,
    CODE_UTF16LE                                                                                          = 65002,
    CODE_UTF16BE                                                                                          = 65003,
    ENDIAN_LITTLE                                                                                         = 0,
    ENDIAN_BIG                                                                                            = 1,
    KEY_FREE                                                                                              = 0,
    KEY_PUSH                                                                                              = 1,
    KEY_PULL                                                                                              = 2,
    KEY_HOLD                                                                                              = 3,
    MOUSE_LEFT                                                                                            = 0,
    MOUSE_RIGHT                                                                                           = 1,
    MOUSE_MIDDLE                                                                                          = 2,
    KEY_ESCAPE                                                                                            = 1,
    KEY_1                                                                                                 = 2,
    KEY_2                                                                                                 = 3,
    KEY_3                                                                                                 = 4,
    KEY_4                                                                                                 = 5,
    KEY_5                                                                                                 = 6,
    KEY_6                                                                                                 = 7,
    KEY_7                                                                                                 = 8,
    KEY_8                                                                                                 = 9,
    KEY_9                                                                                                 = 10,
    KEY_0                                                                                                 = 11,
    KEY_MINUS                                                                                             = 12,
    KEY_EQUALS                                                                                            = 13,
    KEY_BACK                                                                                              = 14,
    KEY_TAB                                                                                               = 15,
    KEY_Q                                                                                                 = 16,
    KEY_W                                                                                                 = 17,
    KEY_E                                                                                                 = 18,
    KEY_R                                                                                                 = 19,
    KEY_T                                                                                                 = 20,
    KEY_Y                                                                                                 = 21,
    KEY_U                                                                                                 = 22,
    KEY_I                                                                                                 = 23,
    KEY_O                                                                                                 = 24,
    KEY_P                                                                                                 = 25,
    KEY_LBRACKET                                                                                          = 26,
    KEY_RBRACKET                                                                                          = 27,
    KEY_RETURN                                                                                            = 28,
    KEY_LCONTROL                                                                                          = 29,
    KEY_A                                                                                                 = 30,
    KEY_S                                                                                                 = 31,
    KEY_D                                                                                                 = 32,
    KEY_F                                                                                                 = 33,
    KEY_G                                                                                                 = 34,
    KEY_H                                                                                                 = 35,
    KEY_J                                                                                                 = 36,
    KEY_K                                                                                                 = 37,
    KEY_L                                                                                                 = 38,
    KEY_SEMICOLON                                                                                         = 39,
    KEY_APOSTROPHE                                                                                        = 40,
    KEY_GRAVE                                                                                             = 41,
    KEY_LSHIFT                                                                                            = 42,
    KEY_BACKSLASH                                                                                         = 43,
    KEY_Z                                                                                                 = 44,
    KEY_X                                                                                                 = 45,
    KEY_C                                                                                                 = 46,
    KEY_V                                                                                                 = 47,
    KEY_B                                                                                                 = 48,
    KEY_N                                                                                                 = 49,
    KEY_M                                                                                                 = 50,
    KEY_COMMA                                                                                             = 51,
    KEY_PERIOD                                                                                            = 52,
    KEY_SLASH                                                                                             = 53,
    KEY_RSHIFT                                                                                            = 54,
    KEY_MULTIPLY                                                                                          = 55,
    KEY_LMENU                                                                                             = 56,
    KEY_SPACE                                                                                             = 57,
    KEY_CAPITAL                                                                                           = 58,
    KEY_F1                                                                                                = 59,
    KEY_F2                                                                                                = 60,
    KEY_F3                                                                                                = 61,
    KEY_F4                                                                                                = 62,
    KEY_F5                                                                                                = 63,
    KEY_F6                                                                                                = 64,
    KEY_F7                                                                                                = 65,
    KEY_F8                                                                                                = 66,
    KEY_F9                                                                                                = 67,
    KEY_F10                                                                                               = 68,
    KEY_NUMLOCK                                                                                           = 69,
    KEY_SCROLL                                                                                            = 70,
    KEY_NUMPAD7                                                                                           = 71,
    KEY_NUMPAD8                                                                                           = 72,
    KEY_NUMPAD9                                                                                           = 73,
    KEY_SUBTRACT                                                                                          = 74,
    KEY_NUMPAD4                                                                                           = 75,
    KEY_NUMPAD5                                                                                           = 76,
    KEY_NUMPAD6                                                                                           = 77,
    KEY_ADD                                                                                               = 78,
    KEY_NUMPAD1                                                                                           = 79,
    KEY_NUMPAD2                                                                                           = 80,
    KEY_NUMPAD3                                                                                           = 81,
    KEY_NUMPAD0                                                                                           = 82,
    KEY_DECIMAL                                                                                           = 83,
    KEY_F11                                                                                               = 87,
    KEY_F12                                                                                               = 88,
    KEY_F13                                                                                               = 100,
    KEY_F14                                                                                               = 101,
    KEY_F15                                                                                               = 102,
    KEY_KANA                                                                                              = 112,
    KEY_CONVERT                                                                                           = 121,
    KEY_NOCONVERT                                                                                         = 123,
    KEY_YEN                                                                                               = 125,
    KEY_NUMPADEQUALS                                                                                      = 141,
    KEY_CIRCUMFLEX                                                                                        = 144,
    KEY_AT                                                                                                = 145,
    KEY_COLON                                                                                             = 146,
    KEY_UNDERLINE                                                                                         = 147,
    KEY_KANJI                                                                                             = 148,
    KEY_STOP                                                                                              = 149,
    KEY_AX                                                                                                = 150,
    KEY_UNLABELED                                                                                         = 151,
    KEY_NUMPADENTER                                                                                       = 156,
    KEY_RCONTROL                                                                                          = 157,
    KEY_NUMPADCOMMA                                                                                       = 179,
    KEY_DIVIDE                                                                                            = 181,
    KEY_SYSRQ                                                                                             = 183,
    KEY_RMENU                                                                                             = 184,
    KEY_PAUSE                                                                                             = 197,
    KEY_HOME                                                                                              = 199,
    KEY_UP                                                                                                = 200,
    KEY_PRIOR                                                                                             = 201,
    KEY_LEFT                                                                                              = 203,
    KEY_RIGHT                                                                                             = 205,
    KEY_END                                                                                               = 207,
    KEY_DOWN                                                                                              = 208,
    KEY_NEXT                                                                                              = 209,
    KEY_INSERT                                                                                            = 210,
    KEY_DELETE                                                                                            = 211,
    KEY_LWIN                                                                                              = 219,
    KEY_RWIN                                                                                              = 220,
    KEY_APPS                                                                                              = 221,
    KEY_POWER                                                                                             = 222,
    KEY_SLEEP                                                                                             = 223,
    COLOR_PERMUTE_RGB[[= script::ScriptConst{.dialects = sx_mask}]]                                       = 620,
    COLOR_PERMUTE_RGBA[[= script::ScriptConst{.dialects = sx_mask}]]                                      = 876,
    FILTER_NONE[[= script::ScriptConst{.dialects = sx_mask}]]                                             = 0,
    FILTER_ANISOTROPIC[[= script::ScriptConst{.dialects = sx_mask}]]                                      = 3,
    OBJ_BASE[[= script::ScriptConst{.dialects = sx_mask}]]                                                = 0,
    IFF_BMP[[= script::ScriptConst{.dialects = sx_mask}]]                                                 = 0,
    IFF_JPG[[= script::ScriptConst{.dialects = sx_mask}]]                                                 = 1,
    IFF_TGA[[= script::ScriptConst{.dialects = sx_mask}]]                                                 = 2,
    IFF_DDS[[= script::ScriptConst{.dialects = sx_mask}]]                                                 = 4,
    IFF_PPM[[= script::ScriptConst{.dialects = sx_mask}]]                                                 = 5,
    SOUND_UNKNOWN[[= script::ScriptConst{.dialects = sx_mask}]]                                           = 0,
    SOUND_WAVE[[= script::ScriptConst{.dialects = sx_mask}]]                                              = 1,
    SOUND_OGG[[= script::ScriptConst{.dialects = sx_mask}]]                                               = 2,
    INFO_FORMAT[[= script::ScriptConst{.dialects = sx_mask}]]                                             = 0,
    INFO_CHANNEL[[= script::ScriptConst{.dialects = sx_mask}]]                                            = 1,
    INFO_AVG_BYTE_PER_SEC[[= script::ScriptConst{.dialects = sx_mask}]]                                   = 3,
    INFO_BLOCK_ALIGN[[= script::ScriptConst{.dialects = sx_mask}]]                                        = 4,
    INFO_BIT_PER_SAMPLE[[= script::ScriptConst{.dialects = sx_mask}]]                                     = 5,
    INFO_POSITION[[= script::ScriptConst{.dialects = sx_mask}]]                                           = 6,
    INFO_POSITION_SAMPLE[[= script::ScriptConst{.dialects = sx_mask}]]                                    = 7,
    INFO_LENGTH[[= script::ScriptConst{.dialects = sx_mask}]]                                             = 8,
    INFO_LENGTH_SAMPLE[[= script::ScriptConst{.dialects = sx_mask}]]                                      = 9,
    CHARSET_ANSI[[= script::ScriptConst{.dialects = sx_mask}]]                                            = 0,
    CHARSET_DEFAULT[[= script::ScriptConst{.dialects = sx_mask}]]                                         = 1,
    CHARSET_SHIFTJIS[[= script::ScriptConst{.dialects = sx_mask}]]                                        = 128,
    CHARSET_HANGUL[[= script::ScriptConst{.dialects = sx_mask}]]                                          = 129,
    CHARSET_JOHAB[[= script::ScriptConst{.dialects = sx_mask}]]                                           = 130,
    CHARSET_CHINESEBIG5[[= script::ScriptConst{.dialects = sx_mask}]]                                     = 136,
    CHARSET_TURKISH[[= script::ScriptConst{.dialects = sx_mask}]]                                         = 162,
    CHARSET_VIETNAMESE[[= script::ScriptConst{.dialects = sx_mask}]]                                      = 163,
    CHARSET_HEBREW[[= script::ScriptConst{.dialects = sx_mask}]]                                          = 177,
    CHARSET_ARABIC[[= script::ScriptConst{.dialects = sx_mask}]]                                          = 178,
    CHARSET_THAI[[= script::ScriptConst{.dialects = sx_mask}]]                                            = 222,
    IFF_PNG[[= script::ScriptConst{.dialects = sx_mask}]]                                                 = 3,
    INFO_SAMPLE_RATE[[= script::ScriptConst{.dialects = sx_mask}]]                                        = 2,
    OBJ_PARTICLE_LIST_2D[[= script::ScriptConst{.dialects = sx_mask}]]                                    = 7,
    OBJ_PARTICLE_LIST_3D[[= script::ScriptConst{.dialects = sx_mask}]]                                    = 8,
    ZL_OBJ_PRIMITIVE_2D[[= script::ScriptConst{.dialects = zl_mask, .name = "OBJ_PRIMITIVE_2D"}]]         = 3,
    ZL_OBJ_SPRITE_2D[[= script::ScriptConst{.dialects = zl_mask, .name = "OBJ_SPRITE_2D"}]]               = 4,
    ZL_OBJ_SPRITE_LIST_2D[[= script::ScriptConst{.dialects = zl_mask, .name = "OBJ_SPRITE_LIST_2D"}]]     = 5,
    ZL_OBJ_PRIMITIVE_3D[[= script::ScriptConst{.dialects = zl_mask, .name = "OBJ_PRIMITIVE_3D"}]]         = 6,
    ZL_OBJ_SPRITE_3D[[= script::ScriptConst{.dialects = zl_mask, .name = "OBJ_SPRITE_3D"}]]               = 7,
    ZL_OBJ_TRAJECTORY_3D[[= script::ScriptConst{.dialects = zl_mask, .name = "OBJ_TRAJECTORY_3D"}]]       = 8,
    ZL_OBJ_PARTICLE_LIST_2D[[= script::ScriptConst{.dialects = zl_mask, .name = "OBJ_PARTICLE_LIST_2D"}]] = 9,
    ZL_OBJ_PARTICLE_LIST_3D[[= script::ScriptConst{.dialects = zl_mask, .name = "OBJ_PARTICLE_LIST_3D"}]] = 10,
    ZL_OBJ_SHADER[[= script::ScriptConst{.dialects = zl_mask, .name = "OBJ_SHADER"}]]                     = 11,
    ZL_OBJ_MESH[[= script::ScriptConst{.dialects = zl_mask, .name = "OBJ_MESH"}]]                         = 12,
    ZL_OBJ_TEXT[[= script::ScriptConst{.dialects = zl_mask, .name = "OBJ_TEXT"}]]                         = 13,
    ZL_OBJ_SOUND[[= script::ScriptConst{.dialects = zl_mask, .name = "OBJ_SOUND"}]]                       = 14,
    ZL_OBJ_FILE_TEXT[[= script::ScriptConst{.dialects = zl_mask, .name = "OBJ_FILE_TEXT"}]]               = 15,
    ZL_OBJ_FILE_BINARY[[= script::ScriptConst{.dialects = zl_mask, .name = "OBJ_FILE_BINARY"}]]           = 16,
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
  DxScript(DxScript const&)                    = delete;
  DxScript(DxScript&&)                         = delete;
  auto operator=(DxScript const&) -> DxScript& = delete;
  auto operator=(DxScript&&) -> DxScript&      = delete;
  auto connect(Device&) -> void;

  auto set_object_manager(std::shared_ptr<dx::Objects> manager) -> void {
    if (manager) obj_manager_ = std::move(manager);
  }

  [[nodiscard]] auto get_object_manager() const { return obj_manager_; }

  [[nodiscard]] auto& object_table() { return *obj_manager_; }

  auto set_max_object(int max) -> void { object_table().set_max_object(max); }

  auto set_render_bucket_capacity(int n) -> void { object_table().set_render_bucket_capacity(n); }

  auto add_object(Entry const&, bool active = true) -> int;

  auto set_object_active(int id, bool active) -> void {
    if (id >= 0) object_table().set_object_active(id, active);
  }

  [[nodiscard]] auto get_object(int id) -> Entry { return object_table().get_object(id); }

  [[nodiscard]] auto get_object_pointer(int id) -> Object* {
    return id < 0 ? nullptr : object_table().get_object_pointer(static_cast<unsigned>(id));
  }

  auto delete_object(int id) -> void { object_table().delete_object(id); }

  auto clear_object() -> void { object_table().clear_object(); }

  auto work_object() -> void { object_table().work_object(); }

  auto render_object() -> void { object_table().render_object(); }

  auto add_mesh_resource(std::string name, std::shared_ptr<Mesh> mesh) -> void {
    map_mesh_.insert_or_assign(std::move(name), std::move(mesh));
  }

  Ports ports_{};

 protected:
  using StageClone = auto(DxScript&, int) -> int;
  StageClone* clone_stage_{};
  auto        clone_plain(int id) -> int;
  auto        clone_shell(Object& source, Entry const& copy) -> int;

  static constexpr std::size_t k_max_texture_path_cache = 256;

  struct TexturePathEntry {
    std::string                raw;
    std::string                canonical;
    std::uint64_t              script_version{};
    std::uint64_t              manager_version{};
    std::weak_ptr<TextureData> cached;
  };

  std::shared_ptr<dx::Objects>                            obj_manager_ = std::make_unique<dx::Objects>();
  auto                                                    render_color(int id) -> std::uint32_t;
  auto                                                    set_filter(int id, unsigned slot, int filter) -> void;
  auto                                                    particle(int id) -> ParticleList*;
  std::map<std::string, Image>                            map_texture_;
  std::uint64_t                                           sound_failures_{};
  ScriptValue                                             last_texture_key_;
  TexturePathEntry*                                       last_texture_path_{};
  std::uint64_t                                           map_texture_version_{1};
  std::map<std::u32string, TexturePathEntry, std::less<>> texture_paths_;
  [[nodiscard]] auto                           sound_player(std::string const& path, bool play) -> runtime::Player;
  std::map<std::string, runtime::SoundSource>  sound_sources_;
  std::map<std::string, runtime::Player>       map_sound_player_;
  std::map<std::string, std::shared_ptr<Mesh>> map_mesh_;

 public:
  enum class Transform : std::uint8_t { position, angle, scale };

  template<Transform part, auto axis>
  auto render_component(int id) -> float {
    auto& manager = object_table();
    float result  = 0;
    if constexpr (part == Transform::position) {
      if (typed_script() && !manager.is_existing_object(static_cast<unsigned>(id))) {
        if (!ports_.graphics || axis == &math::Vec3::z) return 0;
        return static_cast<float>(ports_.graphics->invalid_position[axis == &math::Vec3::y]);
      }
    }
    if (manager.is_sprite_slot(static_cast<unsigned>(id))) {
      auto const row     = manager.row_index(static_cast<unsigned>(id));
      auto&      columns = manager.sprites_;
      if constexpr (part == Transform::position) result = columns.position[row].*axis;
      if constexpr (part == Transform::angle) result = columns.angle[row].*axis;
      if constexpr (part == Transform::scale) result = columns.scale[row].*axis;
    } else if (manager.is_body_slot(static_cast<unsigned>(id))) {
      auto const row     = manager.row_index(static_cast<unsigned>(id));
      auto&      columns = manager.body_columns(static_cast<unsigned>(id));
      if constexpr (part == Transform::position) {
        if constexpr (axis == &math::Vec3::z) result = columns.z[row];
        else result = static_cast<float>(manager.body_axis_ref(id, axis == &math::Vec3::y));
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

  auto Func_ObjRender_GetX(int id) -> float;

  auto Func_ObjRender_GetY(int id) -> float;

  auto Func_ObjRender_GetZ(int id) -> float;

  auto Func_ObjRender_GetAngleX(int id) -> float;

  auto Func_ObjRender_GetAngleY(int id) -> float;

  auto Func_ObjRender_GetAngleZ(int id) -> float;

  auto Func_ObjRender_GetScaleX(int id) -> float;

  auto Func_ObjRender_GetScaleY(int id) -> float;

  auto Func_ObjRender_GetScaleZ(int id) -> float;

  auto clear_resources() -> void;

  auto find_texture(std::string const& name) -> Image;

  auto Func_InstallFont(std::string const& path) -> bool;

  auto Func_LoadSound(std::string path) -> bool;

  auto Func_RemoveSound(std::string path) -> void;

  struct PlayBGMArgs {
    using Signature = Parameters<std::string, double, double>;
    std::string path{};
    double      loop_begin_frame{};
    double      loop_end_frame{};
  };

  auto Func_PlayBGM(PlayBGMArgs params) -> void;

  auto Func_PlaySE(std::string path) -> void;

  auto Func_StopSound(std::string path) -> void;

  auto Func_GetKeyState(int key) -> int;

  auto Func_GetMouseX() -> double;

  auto Func_GetMouseY() -> double;

  auto Func_GetMouseMoveZ() -> double;

  auto Func_GetMouseState(double button) -> int;

  auto Func_GetVirtualKeyState(int key) -> int;

  auto Func_SetVirtualKeyState(double key, double input_state) -> void;

  auto Func_GetScreenWidth() -> int;

  auto Func_GetScreenHeight() -> int;

  auto Func_LoadTexture(std::string path) -> bool;

  auto Func_LoadTextureInLoadThread(std::string path) -> bool;

  auto Func_RemoveTexture(std::string path) -> void;

  auto Func_GetTextureWidth(std::string path) -> double;

  auto Func_GetTextureHeight(std::string path) -> double;

  auto Func_SetFogEnable(bool b_enable) -> void;

  auto Func_SetFogParam(double start, double end, int r, int g, int b) -> void;

  auto Func_CreateRenderTarget(std::string const& name) -> bool;

  auto Func_SetRenderTarget(std::string const& name) -> void;

  auto Func_GetTransitionRenderTargetName() -> std::string;

  auto save_rendered_texture(std::string_view name, std::string_view path, int l, int t, int r, int b, int format)
    -> bool;

  struct SaveRenderedTextureA1Args {
    using Signature = Parameters<std::string, std::string>;
    std::string name_texture{};
    std::string path{};
  };

  auto Func_SaveRenderedTextureA1(SaveRenderedTextureA1Args params) -> ScriptValue;

  struct SaveRenderedTextureA2Args {
    using Signature = Parameters<std::string, std::string, int, int, int, int>;
    std::string name_texture{};
    std::string path{};
    int         rc_left{};
    int         rc_top{};
    int         rc_right{};
    int         rc_bottom{};
  };

  auto Func_SaveRenderedTextureA2(SaveRenderedTextureA2Args params) -> ScriptValue;

  struct IsPixelShaderSupportedArgs {
    using Signature = Parameters<double, double>;
    double major_version{};
    double minor_version{};
  };

  auto Func_IsPixelShaderSupported(IsPixelShaderSupportedArgs params) -> bool;

  struct SetShaderArgs {
    using Signature = Parameters<int, double, double>;
    int    id{};
    double min{};
    double max{};
  };

  auto Func_SetShader(SetShaderArgs params) -> void;

  auto Func_SetShaderI(int id, double first, double last) -> void;

  auto Func_ResetShader(double min, double max) -> void;

  auto Func_ResetShaderI(double first, double last) -> void;

  auto Func_SetCameraFocusX(double setting) -> void;

  auto Func_SetCameraFocusY(double setting) -> void;

  auto Func_SetCameraFocusZ(double setting) -> void;

  struct SetCameraFocusXYZArgs {
    using Signature = Parameters<float, float, float>;
    float x{};
    float y{};
    float z{};
  };

  auto Func_SetCameraFocusXYZ(SetCameraFocusXYZArgs params) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto SetCameraMode(int mode) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto SetCameraPosEye(double x, double y, double z) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto SetCameraPosLookAt(double x, double y, double z) -> void;

  auto Func_SetCameraRadius(double setting) -> void;

  auto Func_SetCameraAzimuthAngle(double setting) -> void;

  auto Func_SetCameraElevationAngle(double setting) -> void;

  auto Func_SetCameraYaw(double setting) -> void;

  auto Func_SetCameraPitch(double setting) -> void;

  auto Func_SetCameraRoll(double setting) -> void;

  auto Func_GetCameraX() -> double;

  auto Func_GetCameraY() -> double;

  auto Func_GetCameraZ() -> double;

  auto Func_GetCameraFocusX() -> double;

  auto Func_GetCameraFocusY() -> double;

  auto Func_GetCameraFocusZ() -> double;

  auto Func_GetCameraRadius() -> double;

  auto Func_GetCameraAzimuthAngle() -> double;

  auto Func_GetCameraElevationAngle() -> double;

  auto Func_GetCameraYaw() -> double;

  auto Func_GetCameraPitch() -> double;

  auto Func_GetCameraRoll() -> double;

  auto Func_SetCameraPerspectiveClip(double clip_near, double clip_far) -> void;

  auto Func_Set2DCameraFocusX(double setting) -> void;

  auto Func_Set2DCameraFocusY(double setting) -> void;

  auto Func_Set2DCameraAngleZ(double setting) -> void;

  auto Func_Set2DCameraRatio(double setting) -> void;

  auto Func_Set2DCameraRatioX(double setting) -> void;

  auto Func_Set2DCameraRatioY(double setting) -> void;

  auto Func_Reset2DCamera() -> void;

  auto Func_Get2DCameraX() -> double;

  auto Func_Get2DCameraY() -> double;

  auto Func_Get2DCameraAngleZ() -> double;

  auto Func_Get2DCameraRatio() -> double;

  auto Func_Get2DCameraRatioX() -> double;

  auto Func_Get2DCameraRatioY() -> double;

  auto Func_GetObjectDistance(int id1, int id2) -> double;

  auto Func_GetObject2dPosition(int id) -> std::vector<double>;

  auto Func_Get2dPosition(double px, double py, double pz) -> std::vector<double>;

  auto Func_Obj_Delete(int id) -> void;

  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpriteAnim_StartAnimation"}]] auto
    sprite_start_animation(int id, int animation, bool reversed, int loops) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpriteAnim_StartAnimation"}]] auto
    sprite_start_animation(int id, int animation, bool reversed) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpriteAnim_PauseAnimation"}]] auto sprite_pause_animation(
    int id
  ) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpriteAnim_ResumeAnimation"}]] auto sprite_resume_animation(
    int id
  ) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpriteAnim_StopAnimation"}]] auto sprite_stop_animation(int id)
    -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpriteAnim_ClearAnimation"}]] auto
    sprite_clear_animation(int id, int animation) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpriteAnim_ClearAllAnimation"}]] auto
    sprite_clear_all_animation(int id) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpriteAnim_GetAnimationID"}]] auto sprite_get_animation_id(
    int id
  ) -> int;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpriteAnim_IsReversedAnimation"}]] auto
    sprite_is_reversed_animation(int id) -> bool;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpriteAnim_AddAnimationFrame"}]] auto
    sprite_add_animation_frame(int id, int animation, int length, int left, int top, int right, int bottom) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpriteAnim_AddAnimationFrame"}]] auto
    sprite_add_animation_frame(int id, int animation, int length, ScriptValue const& rect) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpriteAnim_IsCompleteAnimation"}]] auto
    sprite_is_complete_animation(int id) -> bool;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpriteAnim_IsCompleteLoop"}]] auto sprite_is_complete_loop(
    int id
  ) -> bool;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpriteAnim_IsCompleteFrame"}]] auto sprite_is_complete_frame(
    int id
  ) -> bool;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpriteAnim_IsAnimating"}]] auto sprite_is_animating(int id)
    -> bool;

  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpline_Create"}]] auto spline_create() -> int;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpline_AddNode"}]] auto
    spline_add_node(int id, double x, double y) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpline_AddNode"}]] auto
    spline_add_node(int id, double x, double y, double z) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpline_AddNode"}]] auto
    spline_add_node(int id, double x, double y, double dx, double dy) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpline_AddNode"}]] auto
    spline_add_node(int id, double x, double y, double z, double dx, double dy, double dz) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpline_SetNode"}]] auto
    spline_set_node(int id, int index, double x, double y, double z, double dx, double dy, double dz) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpline_GetNode"}]] auto spline_get_node(int id, int index)
    -> std::vector<double>;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpline_GetNodeCount"}]] auto spline_get_node_count(int id)
    -> int;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpline_GetArcLength"}]] auto
    spline_get_arc_length(int id, double t) -> double;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpline_Align"}]] auto spline_align(int id) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpline_Lerp"}]] auto  spline_lerp(int id, double t)
    -> std::vector<double>;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpline_LerpArc"}]] auto spline_lerp_arc(int id, double t)
    -> std::vector<double>;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpring_Create"}]] auto spring_create() -> int;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpring_Step"}]] auto   spring_step(int id) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpring_SetGravity"}]] auto
    spring_set_gravity(int id, double x, double y, double z) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpring_SetGlobalDrag"}]] auto
    spring_set_global_drag(int id, double drag) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpring_AddNode"}]] auto
    spring_add_node(int id, double x, double y, double z, double vx, double vy, double vz, double mass, bool movable)
      -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpring_SetNode"}]] auto spring_set_node(
    int    id,
    int    index,
    double x,
    double y,
    double z,
    double vx,
    double vy,
    double vz,
    double mass,
    bool   movable
  ) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpring_GetNode"}]] auto spring_get_node(int id, int index)
    -> std::vector<double>;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpring_RemoveNode"}]] auto spring_remove_node(int id, int index)
    -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpring_AddSpring"}]] auto
    spring_add_spring(int id, int a, int b, double stiffness, double damping, double rest) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpring_SetSpring"}]] auto
    spring_set_spring(int id, int index, int a, int b, double stiffness, double damping, double rest) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpring_GetSpring"}]] auto spring_get_spring(int id, int index)
    -> std::vector<double>;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpring_RemoveSpring"}]] auto
    spring_remove_spring(int id, int index) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpring_AddPlane"}]] auto spring_add_plane(
    int    id,
    double x,
    double y,
    double z,
    double nx,
    double ny,
    double nz,
    double stiffness,
    double damping,
    double epsilon
  ) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpring_SetPlane"}]] auto
    spring_set_plane(int id, int index, double x, double y, double z, double nx, double ny, double nz) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpring_SetPlane"}]] auto spring_set_plane(
    int    id,
    int    index,
    double x,
    double y,
    double z,
    double nx,
    double ny,
    double nz,
    double stiffness,
    double damping,
    double epsilon
  ) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpring_GetPlane"}]] auto spring_get_plane(int id, int index)
    -> std::vector<double>;
  [[= script::ScriptFn{.dialects = zl_mask, .name = "ObjSpring_RemovePlane"}]] auto
    spring_remove_plane(int id, int index) -> void;

  [[= script::ScriptFn{
    .dialects = sx_mask
  }]] auto ClearRenderTargetA2(std::string_view name, int a, int r, int g, int b) -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto
    ClearRenderTargetA3(std::string_view name, int r, int g, int b, int a, int left, int top, int right, int bottom)
      -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ColorHexRGBtoHSV(std::int64_t color) -> ScriptValue;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ColorRGBtoHSV(int r, int g, int b) -> ScriptValue;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto GetCameraProjectionMatrix() -> std::vector<double>;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto GetCameraViewMatrix() -> std::vector<double>;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto GetCameraViewProjectionMatrix() -> std::vector<double>;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto GetObjectDistanceSq(int first, int second) -> double;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto GetSoundDivisionVolumeRate(int group) -> double;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto GetVirtualKeyMapping(int key) -> ScriptValue;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto GetWindowedHeight() -> int;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto GetWindowedWidth() -> int;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto IsFullscreenMode() -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto IsVertexShaderSupported(int major, int minor) -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto LoadMesh(std::string path) -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto LoadTextureEx(std::string path, bool mipmap, bool npot) -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto LoadTextureInLoadThreadEx(std::string path, bool mipmap, bool npot)
    -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto MatrixAdd(ScriptValue const& left, ScriptValue const& right)
    -> std::vector<double>;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto MatrixDeterminant(ScriptValue const& matrix) -> double;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto MatrixDivide(ScriptValue const& left, ScriptValue const& right)
    -> std::vector<double>;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto MatrixIdentity() -> std::vector<double>;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto MatrixInverse(ScriptValue const& matrix) -> std::vector<double>;
  [[= script::ScriptFn{
    .dialects = sx_mask
  }]] auto MatrixLookAtLH(ScriptValue const& eye, ScriptValue const& target, ScriptValue const& up)
    -> std::vector<double>;
  [[= script::ScriptFn{
    .dialects = sx_mask
  }]] auto MatrixLookAtRH(ScriptValue const& eye, ScriptValue const& target, ScriptValue const& up)
    -> std::vector<double>;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto MatrixRotate(ScriptValue const& matrix, double x, double y, double z)
    -> std::vector<double>;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto MatrixSubtract(ScriptValue const& left, ScriptValue const& right)
    -> std::vector<double>;
  [[= script::ScriptFn{
    .dialects = sx_mask
  }]] auto MatrixTransformVector(ScriptValue const& vector, ScriptValue const& matrix) -> std::vector<double>;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto MatrixTranspose(ScriptValue const& matrix) -> std::vector<double>;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjFileB_GetLastRead(int id) -> std::int64_t;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjParticleList_ClearInstance(int id) -> void;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjParticleList_SetAutoClearInstance(int id, bool enable) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjPrim_GetPrimitiveType(int id) -> int;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjPrim_GetTexture(int id) -> std::string;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjPrim_GetVertexAlpha(int id, int index) -> double;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjPrim_GetVertexColor(int id, int index) -> ScriptValue;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjPrim_GetVertexColorHex(int id, int index) -> int;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjRender_GetColor(int id) -> ScriptValue;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjRender_Render(int id) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjRender_SetEnableDefaultTransformMatrix(int id, bool enable)
    -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjRender_SetRelativeObject(int id, int parent) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjRender_SetTextureFilter(int id, int min, int mag, int mip)
    -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShader_GetFloat(int id, std::string_view name) -> double;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShader_GetInt(int id, std::string_view name) -> int;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShader_GetIntArray(int id, std::string_view name) -> ScriptValue;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShader_GetMatrix(int id, std::string_view name)
    -> std::vector<double>;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShader_GetMatrixArray(int id, std::string_view name)
    -> ScriptValue;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShader_GetTexture(int id, std::string_view name) -> std::string;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShader_GetVector(int id, std::string_view name)
    -> std::vector<double>;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShader_SetShaderT(int id, std::string name, std::string source)
    -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShader_ValidateTechnique(int id, std::string_view name) -> bool;
  [[= script::ScriptFn{
    .dialects = sx_mask
  }]] auto ObjSound_GetSamplesFFT(int id, int duration, int resolution, bool logarithmic) -> std::vector<double>;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjText_GetText(int id) -> std::string;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjText_SetFixedWidth(int id, int width) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjText_SetVerticalAlignment(int id, int alignment) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto Obj_Clone(int id) -> int;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto Obj_CopyValueTable(int dest, int source, int mode) -> std::int64_t;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto Obj_CopyValueTableI(int dest, int source, int mode) -> std::int64_t;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto Obj_GetExistFrame(int id) -> std::int64_t;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto Obj_GetParentScriptID(int id) -> std::int64_t;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto Obj_SetParentScriptID(int id) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto Obj_SetParentScriptID(int id, std::int64_t owner) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto RemoveMesh(std::string path) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto SetEnableAntiAliasing(bool enable) -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto SetFullscreenDisplayShader(int id) -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto SetSoundDivisionVolumeRate(int group, double rate) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto SetWindowedDisplayMatrix(ScriptValue const& matrix) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto SetWindowedDisplayShader(int id) -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjMesh_SetColor(int id, std::int64_t color) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjText_SetVertexColor(int id, std::int64_t color) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjFileB_WriteBoolean(int id, bool value) -> int;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjFileB_WriteByte(int id, int value) -> int;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjFileB_WriteShort(int id, int value) -> int;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjFileB_WriteInteger(int id, int value) -> int;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjFileB_WriteLong(int id, std::int64_t value) -> int;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjFileB_WriteFloat(int id, double value) -> double;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjFileB_WriteDouble(int id, double value) -> double;
  [[= script::ScriptFn{
    .dialects = sx_mask
  }]] auto IsIntersected_Circle_Circle(double a_x, double a_y, double a_r, double b_x, double b_y, double b_r) -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto
    IsIntersected_Circle_Ellipse(double a_x, double a_y, double a_r, double b_x, double b_y, double b_rx, double b_ry)
      -> bool;
  [[= script::ScriptFn{
    .dialects = sx_mask
  }]] auto IsIntersected_Circle_Polygon(double a_x, double a_y, double a_r, ScriptValue const& b_points) -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto IsIntersected_Circle_RegularPolygon(
    double a_x,
    double a_y,
    double a_r,
    double b_x,
    double b_y,
    double b_r,
    int    b_sides,
    double b_angle
  ) -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto IsIntersected_Line_Circle(
    double a_x1,
    double a_y1,
    double a_x2,
    double a_y2,
    double a_w,
    double b_x,
    double b_y,
    double b_r
  ) -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto IsIntersected_Line_Ellipse(
    double a_x1,
    double a_y1,
    double a_x2,
    double a_y2,
    double a_w,
    double b_x,
    double b_y,
    double b_rx,
    double b_ry
  ) -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto IsIntersected_Line_Line(
    double a_x1,
    double a_y1,
    double a_x2,
    double a_y2,
    double a_w,
    double b_x1,
    double b_y1,
    double b_x2,
    double b_y2,
    double b_w
  ) -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto IsIntersected_Line_Polygon(
    double             a_x1,
    double             a_y1,
    double             a_x2,
    double             a_y2,
    double             a_w,
    ScriptValue const& b_points
  ) -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto IsIntersected_Line_RegularPolygon(
    double a_x1,
    double a_y1,
    double a_x2,
    double a_y2,
    double a_w,
    double b_x,
    double b_y,
    double b_r,
    int    b_sides,
    double b_angle
  ) -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto
    IsIntersected_Point_Line(double a_x, double a_y, double b_x1, double b_y1, double b_x2, double b_y2, double b_w)
      -> bool;
  [[= script::ScriptFn{
    .dialects = sx_mask
  }]] auto IsIntersected_Point_Polygon(double a_x, double a_y, ScriptValue const& b_points) -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto IsIntersected_Point_RegularPolygon(
    double a_x,
    double a_y,
    double b_x,
    double b_y,
    double b_r,
    int    b_sides,
    double b_angle
  ) -> bool;
  [[= script::ScriptFn{
    .dialects = sx_mask
  }]] auto IsIntersected_Polygon_Ellipse(ScriptValue const& a_points, double b_x, double b_y, double b_rx, double b_ry)
    -> bool;
  [[= script::ScriptFn{
    .dialects = sx_mask
  }]] auto IsIntersected_Polygon_Polygon(ScriptValue const& a_points, ScriptValue const& b_points) -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto IsIntersected_Polygon_RegularPolygon(
    ScriptValue const& a_points,
    double             b_x,
    double             b_y,
    double             b_r,
    int                b_sides,
    double             b_angle
  ) -> bool;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto Obj_Create() -> int;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto Obj_IsExists(int id) -> bool;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto GetMonitorWidth() -> int;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto GetMonitorHeight() -> int;

  [[= script::ScriptFn{.dialects = zl_mask, .leaf = true}]] auto IsLoadThreadLoading() -> bool;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto MatrixMultiply(ScriptValue const& a, ScriptValue const& b)
    -> std::vector<double>;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto SetFullscreenDisplayMatrix(ScriptValue const& mat) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ColorHSVtoRGB(double h, double s, double v) -> ScriptValue;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ColorHSVtoHexRGB(double h, double s, double v) -> std::int64_t;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ColorHexToARGB(std::int64_t color) -> ScriptValue;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ColorHexToARGB(std::int64_t color, int permute) -> ScriptValue;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ColorARGBToHex(ScriptValue const& values) -> std::int64_t;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ColorARGBToHex(int a, int r, int g, int b) -> std::int64_t;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto CreateRenderTargetEx(std::string_view name, int width, int height)
    -> bool;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ClearRenderTargetA1(std::string_view name) -> bool;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto SetInvalidPositionReturn(double x, double y) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto RemoveShader(std::string_view path) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto LoadShader(std::string_view path) -> bool;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto ObjRender_GetAlpha(int id) -> double;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto ObjRender_GetColorHex(int id) -> std::int64_t;

  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjRender_GetPosition(int id) -> std::vector<double>;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjRender_SetRenderTarget(int id, std::string_view name) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjRender_SetTextureFilterMin(int id, int filter) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjRender_SetTextureFilterMag(int id, int filter) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjRender_SetTextureFilterMip(int id, int filter) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjRender_SetVertexShaderRenderingMode(int id, bool enable) -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto
    ObjPrim_SetVertexColorHSV(int id, int index, double h, double s, double v) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjPrim_SetVertexIndex(int id, ScriptValue const& values) -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto
    ObjSpriteList2D_SetAutoClearVertexCount(int id, bool enable) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjText_SetFontCharacterSet(int id, int charset) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjText_SetFontWeight(int id, int weight) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjText_SetFontUnderLine(int id, bool enable) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjSound_GetInfo(int id, int info) -> ScriptValue;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjSound_Seek(int id, double seconds) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjSound_SeekSampleCount(int id, std::int64_t sample) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjSound_SetFrequency(int id, double frequency) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjSound_SetResumeEnable(int id, bool enable) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjParticleList_Create(int type) -> int;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjParticleList_AddInstance(int id) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjParticleList_SetPosition(int id, double x, double y, double z)
    -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjParticleList_SetScale(int id, double s) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjParticleList_SetScale(int id, double x, double y, double z)
    -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjParticleList_SetAngle(int id, double x, double y, double z)
    -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjParticleList_SetColor(int id, std::int64_t color) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjParticleList_SetColor(int id, int r, int g, int b) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjParticleList_SetAlpha(int id, int alpha) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjParticleList_SetExtraData(int id, double x, double y, double z)
    -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto
    IsIntersected_Point_Circle(double x, double y, double cx, double cy, double r) -> bool;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto
    IsIntersected_Point_Ellipse(double x, double y, double cx, double cy, double rx, double ry) -> bool;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto Obj_DeleteValueI(int id, std::int64_t key) -> void;
  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto ObjParticleList_SetScaleZ(int id, double value)
    -> void;
  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto GetObjectDeltaAngle(int a, int b) -> double;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto Obj_GetValueI(int id, std::int64_t key) -> ScriptValue;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto
    Obj_GetValueI(int id, std::int64_t key, ScriptValue const& fallback) -> ScriptValue;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto
    Obj_GetValueDI(int id, std::int64_t key, ScriptValue const& fallback) -> ScriptValue;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto
    Obj_SetValueI(int id, std::int64_t key, ScriptValue const& data) -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto Obj_IsValueExistsI(int id, std::int64_t key) -> bool;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShader_GetFloatArray(int id, std::string_view name)
    -> std::vector<double>;

  [[= script::ScriptFn{
    .dialects = sx_mask
  }]] auto SaveRenderedTextureA3(std::string_view name, std::string_view path, int l, int t, int r, int b, int format)
    -> bool;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto ObjParticleList_SetAngleX(int id, double value)
    -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto ObjParticleList_SetAngleY(int id, double value)
    -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto ObjParticleList_SetAngleZ(int id, double value)
    -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto ObjParticleList_SetScaleX(int id, double value)
    -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto ObjParticleList_SetScaleY(int id, double value)
    -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto ObjRender_SetScaleXYZ(int id, double scale) -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto ObjRender_SetColor(int id, std::int64_t color) -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto
    ObjPrim_SetVertexColor(int id, int index, std::int64_t color) -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto ObjText_SetFontColorTop(int id, std::int64_t color)
    -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto ObjText_SetFontColorBottom(int id, std::int64_t color)
    -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto ObjText_SetFontBorderColor(int id, std::int64_t color)
    -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto
    SetFogParam(double start, double end, std::int64_t color) -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto
    ObjSprite2D_SetSourceRect(int id, ScriptValue const& rect) -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto
    ObjSprite2D_SetDestRect(int id, ScriptValue const& rect) -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto
    ObjSpriteList2D_SetSourceRect(int id, ScriptValue const& rect) -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto
    ObjSpriteList2D_SetDestRect(int id, ScriptValue const& rect) -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto
    ObjSprite3D_SetSourceRect(int id, ScriptValue const& rect) -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto
    ObjSprite3D_SetDestRect(int id, ScriptValue const& rect) -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto
    ObjSprite3D_SetSourceDestRect(int id, ScriptValue const& rect) -> void;

  auto Func_Obj_IsDeleted(int id) -> bool;

  auto Func_Obj_SetVisible(int id, bool visible) -> void;

  auto Func_Obj_IsVisible(int id) -> bool;

  struct Obj_SetRenderPriorityArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double priority{};
  };

  auto Func_Obj_SetRenderPriority(Obj_SetRenderPriorityArgs params) -> void;

  struct Obj_SetRenderPriorityIArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double priority{};
  };

  auto Func_Obj_SetRenderPriorityI(Obj_SetRenderPriorityIArgs params) -> void;

  auto Func_Obj_GetRenderPriority(int id) -> double;

  auto Func_Obj_GetRenderPriorityI(int id) -> double;

  enum class PropertyOp : std::uint8_t { read, fallback, write, erase, exists };

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] ScriptValue
    Obj_GetValue(VirtualMachine& vm, int id, ScriptValue const& key, ScriptValue const& fallback) {
    return Func_Obj_GetValueD(vm, id, key, fallback);
  }

  auto Func_Obj_GetValue(VirtualMachine& vm, int id, ScriptValue const& key) -> ScriptValue;

  auto Func_Obj_GetValueD(VirtualMachine& vm, int id, ScriptValue const& key, ScriptValue const& data) -> ScriptValue;

  auto Func_Obj_SetValue(VirtualMachine& vm, int id, ScriptValue const& key, ScriptValue const& data) -> void;

  auto Func_Obj_DeleteValue(VirtualMachine& vm, int id, ScriptValue const& key) -> void;

  auto Func_Obj_IsValueExists(VirtualMachine& vm, int id, ScriptValue const& key) -> ScriptValue;

  auto Func_Obj_GetType(int id) -> int;

  auto Func_ObjRender_SetX(int id, double setting) -> void;

  auto Func_ObjRender_SetY(int id, double setting) -> void;

  auto Func_ObjRender_SetZ(int id, double setting) -> void;

  auto Func_ObjRender_SetPosition(int id, double x, double y, double z) -> void;

  auto Func_ObjRender_SetAngleX(int id, double setting) -> void;

  auto Func_ObjRender_SetAngleY(int id, double setting) -> void;

  auto Func_ObjRender_SetAngleZ(int id, double setting) -> void;

  auto Func_ObjRender_SetAngleXYZ(int id, double x, double y, double z) -> void;

  auto Func_ObjRender_SetScaleX(int id, double setting) -> void;

  auto Func_ObjRender_SetScaleY(int id, double setting) -> void;

  auto Func_ObjRender_SetScaleZ(int id, double setting) -> void;

  auto Func_ObjRender_SetScaleXYZ(int id, double x, double y, double z) -> void;

  struct ObjRender_SetColorArgs {
    using Signature = Parameters<int, int, int, int>;
    int id{};
    int red{};
    int green{};
    int blue{};
  };

  auto Func_ObjRender_SetColor(ObjRender_SetColorArgs params) -> void;

  struct ObjRender_SetColorHSVArgs {
    using Signature = Parameters<int, int, int, int>;
    int id{};
    int hue{};
    int saturation{};
    int brightness{};
  };

  auto Func_ObjRender_SetColorHSV(ObjRender_SetColorHSVArgs params) -> void;

  struct ObjRender_SetAlphaArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int alpha{};
  };

  auto Func_ObjRender_SetAlpha(ObjRender_SetAlphaArgs params) -> void;

  struct ObjRender_SetBlendTypeArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int blend{};
  };

  auto Func_ObjRender_SetBlendType(ObjRender_SetBlendTypeArgs params) -> void;

  auto Func_ObjRender_SetZWrite(int id, bool setting) -> void;

  auto Func_ObjRender_SetZTest(int id, bool setting) -> void;

  auto Func_ObjRender_SetFogEnable(int id, bool setting) -> void;

  auto Func_ObjRender_SetCullingMode(int id, int setting) -> void;

  struct ObjRender_SetRalativeObjectArgs {
    using Signature = Parameters<int, int, std::string>;
    int         id{};
    int         id_relative{};
    std::string name_bone{};
  };

  auto Func_ObjRender_SetRalativeObject(ObjRender_SetRalativeObjectArgs const& params) -> void;

  auto Func_ObjRender_SetPermitCamera(int id, bool b_enable) -> void;

  auto Func_ObjRender_GetBlendType(int id) -> int;

  auto Func_ObjShader_Create() -> int;

  auto Func_ObjShader_SetShaderF(int id, std::string path) -> bool;

  auto Func_ObjShader_SetShaderO(int id1, int id2) -> bool;

  auto Func_ObjShader_ResetShader(int id) -> void;

  auto Func_ObjShader_SetTechnique(int id, std::string const& technique) -> void;

  auto Func_ObjShader_SetMatrix(int id, std::string const& parameter, ScriptValue const& matrix_arg) -> void;

  auto Func_ObjShader_SetMatrixArray(int id, std::string const& parameter, ScriptValue const& matrices) -> void;

  struct ObjShader_SetVectorArgs {
    using Signature = Parameters<int, std::string, double, double, double, double>;
    int         id{};
    std::string parameter{};
    double      x{};
    double      y{};
    double      z{};
    double      w{};
  };

  auto Func_ObjShader_SetVector(ObjShader_SetVectorArgs const& params) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShader_SetInt(int id, std::string const& parameter, int value)
    -> void;
  [[= script::ScriptFn{
    .dialects = sx_mask
  }]] auto ObjShader_SetIntArray(int id, std::string const& parameter, ScriptValue const& values) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjRender_SetLightingEnable(int id, bool enable, bool specular)
    -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjRender_SetLightingDirection(int id, double x, double y, double z)
    -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjRender_SetLightingDiffuseColor(int id, int r, int g, int b)
    -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjRender_SetLightingDiffuseColor(int id, std::int64_t packed)
    -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjRender_SetLightingAmbientColor(int id, int r, int g, int b)
    -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjRender_SetLightingAmbientColor(int id, std::int64_t packed)
    -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjRender_SetLightingSpecularColor(int id, int r, int g, int b)
    -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjRender_SetLightingSpecularColor(int id, std::int64_t packed)
    -> void;

  auto Func_ObjShader_SetFloat(int id, std::string const& parameter, float v_value) -> void;

  auto Func_ObjShader_SetFloatArray(int id, std::string const& parameter, ScriptValue const& values) -> void;

  struct ObjShader_SetTextureArgs {
    using Signature = Parameters<int, std::string, std::string>;
    int         id{};
    std::string parameter{};
    std::string path{};
  };

  auto Func_ObjShader_SetTexture(ObjShader_SetTextureArgs params) -> void;

  auto Func_ObjPrimitive_Create(int type) -> int;

  struct ObjPrimitive_SetPrimitiveTypeArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int primitive{};
  };

  auto Func_ObjPrimitive_SetPrimitiveType(ObjPrimitive_SetPrimitiveTypeArgs params) -> void;

  struct ObjPrimitive_SetVertexCountArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int count{};
  };

  auto Func_ObjPrimitive_SetVertexCount(ObjPrimitive_SetVertexCountArgs params) -> void;

  auto Func_ObjPrimitive_SetTexture(int id, ScriptValue const& path) -> void;

  auto Func_ObjPrimitive_GetVertexCount(int id) -> int;

  struct ObjPrimitive_SetVertexPositionArgs {
    using Signature = Parameters<int, int, double, double, double>;
    int    id{};
    int    index{};
    double x{};
    double y{};
    double z{};
  };

  auto Func_ObjPrimitive_SetVertexPosition(ObjPrimitive_SetVertexPositionArgs params) -> void;

  struct ObjPrimitive_SetVertexUVArgs {
    using Signature = Parameters<int, int, double, double>;
    int    id{};
    int    index{};
    double u{};
    double v{};
  };

  auto Func_ObjPrimitive_SetVertexUV(ObjPrimitive_SetVertexUVArgs params) -> void;

  struct ObjPrimitive_SetVertexUVTArgs {
    using Signature = Parameters<int, int, double, double>;
    int    id{};
    int    index{};
    double u{};
    double v{};
  };

  auto Func_ObjPrimitive_SetVertexUVT(ObjPrimitive_SetVertexUVTArgs params) -> void;

  struct ObjPrimitive_SetVertexColorArgs {
    using Signature = Parameters<int, int, int, int, int>;
    int id{};
    int index{};
    int red{};
    int green{};
    int blue{};
  };

  auto Func_ObjPrimitive_SetVertexColor(ObjPrimitive_SetVertexColorArgs params) -> void;

  struct ObjPrimitive_SetVertexAlphaArgs {
    using Signature = Parameters<int, int, int>;
    int id{};
    int index{};
    int alpha{};
  };

  auto Func_ObjPrimitive_SetVertexAlpha(ObjPrimitive_SetVertexAlphaArgs params) -> void;

  struct ObjPrimitive_GetVertexPositionArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int index{};
  };

  auto Func_ObjPrimitive_GetVertexPosition(ObjPrimitive_GetVertexPositionArgs params) -> std::vector<double>;

  struct ObjSprite2D_SetSourceRectArgs {
    using Signature = Parameters<int, double, double, double, double>;
    int    id{};
    double left{};
    double top{};
    double right{};
    double bottom{};
  };

  auto Func_ObjSprite2D_SetSourceRect(ObjSprite2D_SetSourceRectArgs params) -> void;

  struct ObjSprite2D_SetDestRectArgs {
    using Signature = Parameters<int, double, double, double, double>;
    int    id{};
    double left{};
    double top{};
    double right{};
    double bottom{};
  };

  auto Func_ObjSprite2D_SetDestRect(ObjSprite2D_SetDestRectArgs params) -> void;

  auto Func_ObjSprite2D_SetDestCenter(int id) -> void;

  struct ObjSpriteList2D_SetSourceRectArgs {
    using Signature = Parameters<int, double, double, double, double>;
    int    id{};
    double left{};
    double top{};
    double right{};
    double bottom{};
  };

  auto Func_ObjSpriteList2D_SetSourceRect(ObjSpriteList2D_SetSourceRectArgs params) -> void;

  struct ObjSpriteList2D_SetDestRectArgs {
    using Signature = Parameters<int, double, double, double, double>;
    int    id{};
    double left{};
    double top{};
    double right{};
    double bottom{};
  };

  auto Func_ObjSpriteList2D_SetDestRect(ObjSpriteList2D_SetDestRectArgs params) -> void;

  auto Func_ObjSpriteList2D_SetDestCenter(int id) -> void;

  auto Func_ObjSpriteList2D_AddVertex(int id) -> void;

  auto Func_ObjSpriteList2D_CloseVertex(int id) -> void;

  auto Func_ObjSpriteList2D_ClearVertexCount(int id) -> void;

  struct ObjSprite3D_SetSourceRectArgs {
    using Signature = Parameters<int, double, double, double, double>;
    int    id{};
    double left{};
    double top{};
    double right{};
    double bottom{};
  };

  auto Func_ObjSprite3D_SetSourceRect(ObjSprite3D_SetSourceRectArgs params) -> void;

  struct ObjSprite3D_SetDestRectArgs {
    using Signature = Parameters<int, double, double, double, double>;
    int    id{};
    double left{};
    double top{};
    double right{};
    double bottom{};
  };

  auto Func_ObjSprite3D_SetDestRect(ObjSprite3D_SetDestRectArgs params) -> void;

  struct ObjSprite3D_SetSourceDestRectArgs {
    using Signature = Parameters<int, double, double, double, double>;
    int    id{};
    double left{};
    double top{};
    double right{};
    double bottom{};
  };

  auto Func_ObjSprite3D_SetSourceDestRect(ObjSprite3D_SetSourceDestRectArgs params) -> void;

  auto Func_ObjSprite3D_SetBillboard(int id, bool b_enable) -> void;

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

  auto Func_ObjTrajectory3D_SetInitialPoint(ObjTrajectory3D_SetInitialPointArgs params) -> void;

  struct ObjTrajectory3D_SetAlphaVariationArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double variation{};
  };

  auto Func_ObjTrajectory3D_SetAlphaVariation(ObjTrajectory3D_SetAlphaVariationArgs params) -> void;

  struct ObjTrajectory3D_SetComplementCountArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double count{};
  };

  auto Func_ObjTrajectory3D_SetComplementCount(ObjTrajectory3D_SetComplementCountArgs params) -> void;

  auto Func_ObjMesh_Create() -> int;

  auto Func_ObjMesh_Load(VirtualMachine& vm, int id, std::string path) -> ScriptValue;

  struct ObjMesh_SetColorArgs {
    using Signature = Parameters<int, double, double, double>;
    int    id{};
    double red{};
    double green{};
    double blue{};
  };

  auto Func_ObjMesh_SetColor(ObjMesh_SetColorArgs params) -> void;

  struct ObjMesh_SetAlphaArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double alpha{};
  };

  auto Func_ObjMesh_SetAlpha(ObjMesh_SetAlphaArgs params) -> void;

  auto Func_ObjMesh_SetAnimation(int id, std::string anime, double frame) -> void;

  auto Func_ObjMesh_SetCoordinate2D(int id, bool b_enable) -> void;

  auto Func_ObjMesh_GetPath(int id) -> std::string;

  auto Func_ObjText_Create() -> int;

  auto Func_ObjText_SetText(int id, std::string wstr) -> void;

  auto Func_ObjText_SetFontType(int id, std::string const& wstr) -> void;

  struct ObjText_SetFontSizeArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int size{};
  };

  auto Func_ObjText_SetFontSize(ObjText_SetFontSizeArgs params) -> void;

  auto Func_ObjText_SetFontBold(int id, bool b_bold) -> void;

  struct ObjText_SetFontColorTopArgs {
    using Signature = Parameters<int, int, int, int>;
    int id{};
    int r{};
    int g{};
    int b{};
  };

  auto Func_ObjText_SetFontColorTop(ObjText_SetFontColorTopArgs params) -> void;

  struct ObjText_SetFontColorBottomArgs {
    using Signature = Parameters<int, int, int, int>;
    int id{};
    int r{};
    int g{};
    int b{};
  };

  auto Func_ObjText_SetFontColorBottom(ObjText_SetFontColorBottomArgs params) -> void;

  struct ObjText_SetFontBorderWidthArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int width{};
  };

  auto Func_ObjText_SetFontBorderWidth(ObjText_SetFontBorderWidthArgs params) -> void;

  struct ObjText_SetFontBorderTypeArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int type{};
  };

  auto Func_ObjText_SetFontBorderType(ObjText_SetFontBorderTypeArgs params) -> void;

  struct ObjText_SetFontBorderColorArgs {
    using Signature = Parameters<int, int, int, int>;
    int id{};
    int r{};
    int g{};
    int b{};
  };

  auto Func_ObjText_SetFontBorderColor(ObjText_SetFontBorderColorArgs params) -> void;

  struct ObjText_SetMaxWidthArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int width{};
  };

  auto Func_ObjText_SetMaxWidth(ObjText_SetMaxWidthArgs params) -> void;

  struct ObjText_SetMaxHeightArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int height{};
  };

  auto Func_ObjText_SetMaxHeight(ObjText_SetMaxHeightArgs params) -> void;

  struct ObjText_SetLinePitchArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int pitch{};
  };

  auto Func_ObjText_SetLinePitch(ObjText_SetLinePitchArgs params) -> void;

  struct ObjText_SetSidePitchArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int pitch{};
  };

  auto Func_ObjText_SetSidePitch(ObjText_SetSidePitchArgs params) -> void;

  struct ObjText_SetVertexColorArgs {
    using Signature = Parameters<int, int, int, int, int>;
    int id{};
    int a{};
    int r{};
    int g{};
    int b{};
  };

  auto Func_ObjText_SetVertexColor(ObjText_SetVertexColorArgs params) -> void;

  struct ObjText_SetTransCenterArgs {
    using Signature = Parameters<int, double, double>;
    int    id{};
    double center_x{};
    double center_y{};
  };

  auto Func_ObjText_SetTransCenter(ObjText_SetTransCenterArgs params) -> void;

  auto Func_ObjText_SetAutoTransCenter(int id, bool b_auto_center) -> void;

  struct ObjText_SetHorizontalAlignmentArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int align{};
  };

  auto Func_ObjText_SetHorizontalAlignment(ObjText_SetHorizontalAlignmentArgs params) -> void;

  auto Func_ObjText_SetSyntacticAnalysis(int id, bool b_enable) -> void;

  auto Func_ObjText_GetTextLength(VirtualMachine& vm, int id) -> ScriptValue;

  auto Func_ObjText_GetTextLengthCU(VirtualMachine& vm, int id) -> ScriptValue;

  auto Func_ObjText_GetTextLengthCUL(int id) -> ScriptValue;

  auto Func_ObjText_GetTotalWidth(VirtualMachine& vm, int id) -> ScriptValue;

  auto Func_ObjText_GetTotalHeight(VirtualMachine& vm, int id) -> ScriptValue;

  auto Func_ObjSound_Create() -> int;

  auto Func_ObjSound_Load(VirtualMachine& vm, int id, std::string path) -> ScriptValue;

  auto Func_ObjSound_Play(int id) -> void;

  auto Func_ObjSound_Stop(int id) -> void;

  struct ObjSound_SetVolumeRateArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double rate{};
  };

  auto Func_ObjSound_SetVolumeRate(ObjSound_SetVolumeRateArgs params) -> void;

  struct ObjSound_SetPanRateArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double rate{};
  };

  auto Func_ObjSound_SetPanRate(ObjSound_SetPanRateArgs params) -> void;

  struct ObjSound_SetFadeArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double fade{};
  };

  auto Func_ObjSound_SetFade(ObjSound_SetFadeArgs params) -> void;

  auto Func_ObjSound_SetLoopEnable(int id, bool b_loop) -> void;

  struct ObjSound_SetLoopTimeArgs {
    using Signature = Parameters<int, double, double>;
    int    id{};
    double starting_time{};
    double ending_time{};
  };

  auto Func_ObjSound_SetLoopTime(ObjSound_SetLoopTimeArgs params) -> void;

  struct ObjSound_SetLoopSampleCountArgs {
    using Signature = Parameters<int, double, double>;
    int    id{};
    double start_sample{};
    double end_sample{};
  };

  auto Func_ObjSound_SetLoopSampleCount(ObjSound_SetLoopSampleCountArgs params) -> void;

  auto Func_ObjSound_SetRestartEnable(int id, bool b_restart) -> void;

  struct ObjSound_SetSoundDivisionArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int div{};
  };

  auto Func_ObjSound_SetSoundDivision(ObjSound_SetSoundDivisionArgs params) -> void;

  auto Func_ObjSound_IsPlaying(VirtualMachine& vm, int id) -> ScriptValue;

  auto Func_ObjSound_GetVolumeRate(VirtualMachine& vm, int id) -> ScriptValue;

  auto Func_ObjFile_Create(int type) -> int;

  auto Func_ObjFile_Open(int id, std::string path) -> bool;

  auto Func_ObjFile_OpenNW(int id, std::string path) -> bool;

  auto Func_ObjFile_Store(VirtualMachine& vm, int id) -> ScriptValue;

  auto Func_ObjFile_GetSize(int id) -> std::int64_t;

  auto Func_ObjFileT_GetLineCount(int id) -> int;

  struct ObjFileT_GetLineTextArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int pos{};
  };

  auto Func_ObjFileT_GetLineText(ObjFileT_GetLineTextArgs params) -> std::wstring;

  struct ObjFileT_SplitLineTextArgs {
    using Signature = Parameters<VirtualMachine&, int, int, std::wstring>;
    VirtualMachine& vm;
    int             id{};
    int             pos{};
    std::wstring    delimiter{};
  };

  auto Func_ObjFileT_SplitLineText(ObjFileT_SplitLineTextArgs params) -> ScriptValue;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjFileT_SetLineText(int id, int pos, std::wstring const& line)
    -> void;

  auto Func_ObjFileT_AddLine(int id, std::wstring const& line) -> void;

  auto Func_ObjFileT_ClearLine(int id) -> void;

  struct ObjFileB_SetByteOrderArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int order{};
  };

  auto Func_ObjFileB_SetByteOrder(ObjFileB_SetByteOrderArgs params) -> void;

  struct ObjFileB_SetCharacterCodeArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double encoding{};
  };

  auto Func_ObjFileB_SetCharacterCode(ObjFileB_SetCharacterCodeArgs params) -> void;

  auto Func_ObjFileB_GetPointer(int id) -> int;

  struct ObjFileB_SeekArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int pos{};
  };

  auto Func_ObjFileB_Seek(ObjFileB_SeekArgs params) -> void;

  auto Func_ObjFileB_ReadBoolean(VirtualMachine& vm, int id) -> ScriptValue;

  auto Func_ObjFileB_ReadByte(int id) -> int;

  auto Func_ObjFileB_ReadShort(int id) -> int;

  auto Func_ObjFileB_ReadInteger(int id) -> int;

  auto Func_ObjFileB_ReadLong(int id) -> std::int64_t;

  auto Func_ObjFileB_ReadFloat(int id) -> double;

  auto Func_ObjFileB_ReadDouble(int id) -> double;

  struct ObjFileB_ReadStringArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int read_size{};
  };

  auto Func_ObjFileB_ReadString(ObjFileB_ReadStringArgs params) -> std::wstring;
};

[[nodiscard]] auto dx_functions() noexcept -> std::span<script::NativeFunction const>;
auto               register_dx_bindings(DxScript&) -> void;
#if defined(__clang__)
auto binding_metadata(DxScript*) -> script::BindingMetadata<script::capture_bindings<DxScript>()>;
auto binding_metadata(DxScript::DxConstant*)
  -> script::BindingMetadata<script::capture_constants<DxScript::DxConstant>()>;
#endif
}  // namespace engine::dx
