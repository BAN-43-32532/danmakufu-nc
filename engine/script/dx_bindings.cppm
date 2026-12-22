export module dnc.engine.script.dx_bindings;
import std;
import dnc.engine.script.vm;
import dnc.engine.script.file;
import dnc.engine.scene;
import dnc.engine.render_types;
import dnc.engine.geometry;
import dnc.engine.runtime.graphics;
import dnc.engine.session.render_objects;
import dnc.engine.runtime.host;
import dnc.engine.runtime.input;
import dnc.engine.platform;
import dnc.engine.runtime.texture;
import dnc.engine.runtime.sound;
import dnc.engine.core.utility;
import dnc.engine.unicode;
import dnc.engine.math;
import dnc.engine.world;

export namespace engine::script {
template<class T>
[[nodiscard]] constexpr auto number(double v) noexcept -> T {
  if constexpr (std::same_as<T, bool>) return v != 0;
  else if constexpr (std::is_arithmetic_v<T>) {
    if (
      !std::isfinite(v)
      || v < static_cast<long double>(std::numeric_limits<T>::lowest())
      || v > static_cast<long double>(std::numeric_limits<T>::max())
    )
      return {};
  }
  return static_cast<T>(v);
}

[[nodiscard]] auto argb(int alpha, int red, int green, int blue) noexcept -> std::uint32_t;
[[nodiscard]] auto square(int n) noexcept -> double;

template<int Number>
constexpr auto dx_constant(std::string_view name) -> NativeFunction {
  return {
    name,
    LiteralBinding{[](VirtualMachine* vm, int, ScriptValue const*) {
    return ScriptValue(vm->get_engine()->get_real_type(), static_cast<double>(Number));
  }, Number},
    0
  };
}

inline constexpr std::array dx_constants{
  dx_constant<-1>("ID_INVALID"),
  dx_constant<1>("OBJ_PRIMITIVE_2D"),
  dx_constant<2>("OBJ_SPRITE_2D"),
  dx_constant<3>("OBJ_SPRITE_LIST_2D"),
  dx_constant<4>("OBJ_PRIMITIVE_3D"),
  dx_constant<5>("OBJ_SPRITE_3D"),
  dx_constant<6>("OBJ_TRAJECTORY_3D"),
  dx_constant<7>("OBJ_SHADER"),
  dx_constant<8>("OBJ_MESH"),
  dx_constant<9>("OBJ_TEXT"),
  dx_constant<10>("OBJ_SOUND"),
  dx_constant<11>("OBJ_FILE_TEXT"),
  dx_constant<12>("OBJ_FILE_BINARY"),
  dx_constant<0>("BLEND_NONE"),
  dx_constant<1>("BLEND_ALPHA"),
  dx_constant<2>("BLEND_ADD_RGB"),
  dx_constant<3>("BLEND_ADD_ARGB"),
  dx_constant<4>("BLEND_MULTIPLY"),
  dx_constant<5>("BLEND_SUBTRACT"),
  dx_constant<6>("BLEND_SHADOW"),
  dx_constant<7>("BLEND_INV_DESTRGB"),
  dx_constant<1>("CULL_NONE"),
  dx_constant<2>("CULL_CW"),
  dx_constant<3>("CULL_CCW"),
  dx_constant<1>("PRIMITIVE_POINT_LIST"),
  dx_constant<2>("PRIMITIVE_LINELIST"),
  dx_constant<3>("PRIMITIVE_LINESTRIP"),
  dx_constant<4>("PRIMITIVE_TRIANGLELIST"),
  dx_constant<5>("PRIMITIVE_TRIANGLESTRIP"),
  dx_constant<6>("PRIMITIVE_TRIANGLEFAN"),
  dx_constant<0>("BORDER_NONE"),
  dx_constant<1>("BORDER_FULL"),
  dx_constant<2>("BORDER_SHADOW"),
  dx_constant<0>("SOUND_BGM"),
  dx_constant<1>("SOUND_SE"),
  dx_constant<2>("SOUND_VOICE"),
  dx_constant<0>("ALIGNMENT_LEFT"),
  dx_constant<1>("ALIGNMENT_RIGHT"),
  dx_constant<4>("ALIGNMENT_CENTER"),
  dx_constant<0>("CODE_ACP"),
  dx_constant<65001>("CODE_UTF8"),
  dx_constant<65002>("CODE_UTF16LE"),
  dx_constant<65003>("CODE_UTF16BE"),
  dx_constant<0>("ENDIAN_LITTLE"),
  dx_constant<1>("ENDIAN_BIG"),
  dx_constant<0>("KEY_FREE"),
  dx_constant<1>("KEY_PUSH"),
  dx_constant<2>("KEY_PULL"),
  dx_constant<3>("KEY_HOLD"),
  dx_constant<0>("MOUSE_LEFT"),
  dx_constant<1>("MOUSE_RIGHT"),
  dx_constant<2>("MOUSE_MIDDLE"),
  dx_constant<1>("KEY_ESCAPE"),
  dx_constant<2>("KEY_1"),
  dx_constant<3>("KEY_2"),
  dx_constant<4>("KEY_3"),
  dx_constant<5>("KEY_4"),
  dx_constant<6>("KEY_5"),
  dx_constant<7>("KEY_6"),
  dx_constant<8>("KEY_7"),
  dx_constant<9>("KEY_8"),
  dx_constant<10>("KEY_9"),
  dx_constant<11>("KEY_0"),
  dx_constant<12>("KEY_MINUS"),
  dx_constant<13>("KEY_EQUALS"),
  dx_constant<14>("KEY_BACK"),
  dx_constant<15>("KEY_TAB"),
  dx_constant<16>("KEY_Q"),
  dx_constant<17>("KEY_W"),
  dx_constant<18>("KEY_E"),
  dx_constant<19>("KEY_R"),
  dx_constant<20>("KEY_T"),
  dx_constant<21>("KEY_Y"),
  dx_constant<22>("KEY_U"),
  dx_constant<23>("KEY_I"),
  dx_constant<24>("KEY_O"),
  dx_constant<25>("KEY_P"),
  dx_constant<26>("KEY_LBRACKET"),
  dx_constant<27>("KEY_RBRACKET"),
  dx_constant<28>("KEY_RETURN"),
  dx_constant<29>("KEY_LCONTROL"),
  dx_constant<30>("KEY_A"),
  dx_constant<31>("KEY_S"),
  dx_constant<32>("KEY_D"),
  dx_constant<33>("KEY_F"),
  dx_constant<34>("KEY_G"),
  dx_constant<35>("KEY_H"),
  dx_constant<36>("KEY_J"),
  dx_constant<37>("KEY_K"),
  dx_constant<38>("KEY_L"),
  dx_constant<39>("KEY_SEMICOLON"),
  dx_constant<40>("KEY_APOSTROPHE"),
  dx_constant<41>("KEY_GRAVE"),
  dx_constant<42>("KEY_LSHIFT"),
  dx_constant<43>("KEY_BACKSLASH"),
  dx_constant<44>("KEY_Z"),
  dx_constant<45>("KEY_X"),
  dx_constant<46>("KEY_C"),
  dx_constant<47>("KEY_V"),
  dx_constant<48>("KEY_B"),
  dx_constant<49>("KEY_N"),
  dx_constant<50>("KEY_M"),
  dx_constant<51>("KEY_COMMA"),
  dx_constant<52>("KEY_PERIOD"),
  dx_constant<53>("KEY_SLASH"),
  dx_constant<54>("KEY_RSHIFT"),
  dx_constant<55>("KEY_MULTIPLY"),
  dx_constant<56>("KEY_LMENU"),
  dx_constant<57>("KEY_SPACE"),
  dx_constant<58>("KEY_CAPITAL"),
  dx_constant<59>("KEY_F1"),
  dx_constant<60>("KEY_F2"),
  dx_constant<61>("KEY_F3"),
  dx_constant<62>("KEY_F4"),
  dx_constant<63>("KEY_F5"),
  dx_constant<64>("KEY_F6"),
  dx_constant<65>("KEY_F7"),
  dx_constant<66>("KEY_F8"),
  dx_constant<67>("KEY_F9"),
  dx_constant<68>("KEY_F10"),
  dx_constant<69>("KEY_NUMLOCK"),
  dx_constant<70>("KEY_SCROLL"),
  dx_constant<71>("KEY_NUMPAD7"),
  dx_constant<72>("KEY_NUMPAD8"),
  dx_constant<73>("KEY_NUMPAD9"),
  dx_constant<74>("KEY_SUBTRACT"),
  dx_constant<75>("KEY_NUMPAD4"),
  dx_constant<76>("KEY_NUMPAD5"),
  dx_constant<77>("KEY_NUMPAD6"),
  dx_constant<78>("KEY_ADD"),
  dx_constant<79>("KEY_NUMPAD1"),
  dx_constant<80>("KEY_NUMPAD2"),
  dx_constant<81>("KEY_NUMPAD3"),
  dx_constant<82>("KEY_NUMPAD0"),
  dx_constant<83>("KEY_DECIMAL"),
  dx_constant<87>("KEY_F11"),
  dx_constant<88>("KEY_F12"),
  dx_constant<100>("KEY_F13"),
  dx_constant<101>("KEY_F14"),
  dx_constant<102>("KEY_F15"),
  dx_constant<112>("KEY_KANA"),
  dx_constant<121>("KEY_CONVERT"),
  dx_constant<123>("KEY_NOCONVERT"),
  dx_constant<125>("KEY_YEN"),
  dx_constant<141>("KEY_NUMPADEQUALS"),
  dx_constant<144>("KEY_CIRCUMFLEX"),
  dx_constant<145>("KEY_AT"),
  dx_constant<146>("KEY_COLON"),
  dx_constant<147>("KEY_UNDERLINE"),
  dx_constant<148>("KEY_KANJI"),
  dx_constant<149>("KEY_STOP"),
  dx_constant<150>("KEY_AX"),
  dx_constant<151>("KEY_UNLABELED"),
  dx_constant<156>("KEY_NUMPADENTER"),
  dx_constant<157>("KEY_RCONTROL"),
  dx_constant<179>("KEY_NUMPADCOMMA"),
  dx_constant<181>("KEY_DIVIDE"),
  dx_constant<183>("KEY_SYSRQ"),
  dx_constant<184>("KEY_RMENU"),
  dx_constant<197>("KEY_PAUSE"),
  dx_constant<199>("KEY_HOME"),
  dx_constant<200>("KEY_UP"),
  dx_constant<201>("KEY_PRIOR"),
  dx_constant<203>("KEY_LEFT"),
  dx_constant<205>("KEY_RIGHT"),
  dx_constant<207>("KEY_END"),
  dx_constant<208>("KEY_DOWN"),
  dx_constant<209>("KEY_NEXT"),
  dx_constant<210>("KEY_INSERT"),
  dx_constant<211>("KEY_DELETE"),
  dx_constant<219>("KEY_LWIN"),
  dx_constant<220>("KEY_RWIN"),
  dx_constant<221>("KEY_APPS"),
  dx_constant<222>("KEY_POWER"),
  dx_constant<223>("KEY_SLEEP"),
};
static_assert(dx_constants.size() == 175);

template<class... Args>
struct Parameters {};

struct DxAdapter {
  [[nodiscard]] static bool has_objects(auto& host) noexcept { return host.objManager_ != nullptr; }

  static constexpr unsigned max_direct_args = ::engine::script::max_direct_args;
  using Entry                               = NativeFunction;
  using Kind                                = ::engine::script::Kind;

  template<class T>
  static constexpr bool scalar = std::is_same_v<T, double>
                              || std::is_same_v<T, float>
                              || std::is_same_v<T, int>
                              || std::is_same_v<T, unsigned>
                              || std::is_same_v<T, std::int64_t>
                              || std::is_same_v<T, bool>;

  template<class T>
  static consteval auto kind() -> Kind {
    if constexpr (std::is_same_v<T, bool>) return Kind::boolean;
    else if constexpr (scalar<T>) return Kind::real;
    else if constexpr (std::is_void_v<T> || std::is_same_v<T, ScriptValue>) return Kind::empty;
    else return Kind::array;
  }

  template<class T>
  static decltype(auto) decode(ScriptValue const& arg) {
    if constexpr (std::is_same_v<T, ScriptValue const&>) return (arg);
    else if constexpr (std::is_same_v<std::remove_cvref_t<T>, std::wstring>) return arg.as_string();
    else if constexpr (std::is_same_v<T, bool>) return arg.as_boolean();
    else {
      static_assert(scalar<T>);
      return number<T>(arg.as_real());
    }
  }

  template<class Host, class T>
  static auto encode(VirtualMachine& vm, T result) -> ScriptValue {
    if constexpr (std::is_same_v<T, ScriptValue>) return result;
    else if constexpr (std::is_same_v<T, bool>) return ScriptValue(vm.get_engine()->get_boolean_type(), result);
    else if constexpr (scalar<T>) return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(result));
    else if constexpr (std::is_same_v<T, std::wstring>) return ScriptValue(vm.get_engine()->get_string_type(), result);
    else if constexpr (std::is_same_v<T, std::vector<double>>)
      return static_cast<Host*>(vm.data)->CreateRealArrayValue(result);
    else if constexpr (std::is_same_v<T, std::vector<ScriptValue>>)
      return static_cast<Host*>(vm.data)->CreateValueArrayValue(result);
    else return static_cast<Host*>(vm.data)->CreateStringArrayValue(result);
  }

  template<class Host, auto fn, class R, class... Args>
  struct Thunk {
    template<class T>
    static constexpr bool     context  = std::is_same_v<T, Host&> || std::is_same_v<T, VirtualMachine&>;
    static constexpr unsigned contexts = (0u + ... + unsigned(context<Args>));
    static constexpr unsigned arity    = sizeof...(Args) - contexts;

    template<class T, std::size_t I, class Input>
    static decltype(auto) argument(void* owner, VirtualMachine* vm, Input const* args) {
      static_assert(context<T> == (I < contexts), "Context parameters must precede script arguments");
      if constexpr (std::is_same_v<T, Host&>) return *static_cast<Host*>(owner);
      else if constexpr (std::is_same_v<T, VirtualMachine&>) {
        if constexpr (std::is_same_v<Input, ScriptValue>) return *vm;
        else return *static_cast<Host*>(owner)->machine_;
      } else if constexpr (std::is_same_v<Input, ScriptValue>) return decode<T>(args[I - contexts]);
      else return number<T>(args[I - contexts]);
    }

    template<class Input, std::size_t... I>
    static auto invoke(void* owner, VirtualMachine* vm, Input const* args, std::index_sequence<I...>) -> R {
      if constexpr (requires { (static_cast<Host*>(owner)->*fn)(argument<Args, I>(owner, vm, args)...); })
        return (static_cast<Host*>(owner)->*fn)(argument<Args, I>(owner, vm, args)...);
      else return (static_cast<Host*>(owner)->*fn)({argument<Args, I>(owner, vm, args)...});
    }

    static auto boxed(VirtualMachine* vm, int, ScriptValue const* args) -> ScriptValue {
      if constexpr (std::is_void_v<R>) {
        invoke(vm->data, vm, args, std::index_sequence_for<Args...>{});
        return {};
      } else if constexpr (std::is_same_v<R, ScriptValue>) {
        return invoke(vm->data, vm, args, std::index_sequence_for<Args...>{});
      } else {
        auto result = invoke(vm->data, vm, args, std::index_sequence_for<Args...>{});
        if (vm->get_error()) return {};
        if constexpr (std::is_trivially_copyable_v<R>) return encode<Host>(*vm, result);
        else return encode<Host>(*vm, std::move(result));
      }
    }

    static auto direct(void* owner, double const* args) -> double {
      if constexpr (std::is_void_v<R>) {
        invoke(owner, nullptr, args, std::index_sequence_for<Args...>{});
        return 0.;
      } else return static_cast<double>(invoke(owner, nullptr, args, std::index_sequence_for<Args...>{}));
    }
  };

  template<class Host, auto fn, class Owner, class R, class... Inputs>
  static consteval auto
  bind(std::string_view name, R (Owner::*)(Inputs...), bool leaf = false, NumericBinding numeric = NumericBinding::none)
    -> Entry {
    if constexpr (sizeof...(Inputs) == 1 && (requires { typename Inputs::Signature; } && ...))
      return describe<Host, fn, R>(name, leaf, numeric, typename Inputs::Signature{}...);
    else return describe<Host, fn, R>(name, leaf, numeric, Parameters<Inputs...>{});
  }

  template<class Host, auto fn, class R, class... Args>
  static consteval auto describe(std::string_view name, bool leaf, NumericBinding numeric, Parameters<Args...>)
    -> Entry {
    using Call = Thunk<Host, fn, R, Args...>;
    Entry entry(name, Call::boxed, Call::arity, numeric);
    entry.leaf        = leaf;
    entry.effects     = api_effects(name, leaf, numeric);
    entry.return_kind = kind<R>();
    if constexpr (
      Call::arity <= max_direct_args
      && ((Call::template context<Args> || scalar<Args>) && ...)
      && (std::is_void_v<R> || scalar<R>)
    )
      if (leaf && numeric == NumericBinding::none) entry.direct = Call::direct;
    return entry;
  }
};

// One script owns these maps and runs on one VM thread. Shared assets synchronize in the catalogs.
template<class Host, class Ports>
class DxBindings {
 public:
  DxBindings() = default;

  explicit DxBindings(Ports const& adapters): ports(adapters) {}

  auto& host() noexcept { return static_cast<Host&>(*this); }

  using PathProperty               = utility::PathProperty;
  using TextureData                = runtime::TextureEntry;
  using SoundPlayer                = runtime::SoundPlayerState;
  using DxBinaryFileObject         = typename Ports::DxBinaryFileObject;
  using DxFileObject               = typename Ports::DxFileObject;
  using DxMesh                     = typename Ports::DxMesh;
  using DxScriptMeshObject         = typename Ports::DxScriptMeshObject;
  using DxScriptObjectBase         = typename Ports::DxScriptObjectBase;
  using DxScriptObjectManager      = typename Ports::DxScriptObjectManager;
  using DxScriptPrimitiveObject    = typename Ports::DxScriptPrimitiveObject;
  using DxScriptPrimitiveObject2D  = typename Ports::DxScriptPrimitiveObject2D;
  using DxScriptPrimitiveObject3D  = typename Ports::DxScriptPrimitiveObject3D;
  using DxScriptRenderObject       = typename Ports::DxScriptRenderObject;
  using DxScriptShaderObject       = typename Ports::DxScriptShaderObject;
  using DxScriptSpriteListObject2D = typename Ports::DxScriptSpriteListObject2D;
  using DxScriptSpriteObject3D     = typename Ports::DxScriptSpriteObject3D;
  using DxScriptTextObject         = typename Ports::DxScriptTextObject;
  using DxScriptTrajectoryObject3D = typename Ports::DxScriptTrajectoryObject3D;
  using DxSoundObject              = typename Ports::DxSoundObject;
  using DxTextFileObject           = typename Ports::DxTextFileObject;
  using RECT                       = typename Ports::RECT;
  using RECT_D                     = typename Ports::RECT_D;
  using Shader                     = typename Ports::Shader;
  using Texture                    = typename Ports::Texture;

 protected:
  Ports ports{};

  std::map<std::wstring, typename Ports::TextureRef> mapTexture_;
  static constexpr std::size_t                       kMaxTexturePathCache = 256;

  struct TexturePathEntry {
    std::wstring               raw;
    std::wstring               canonical;
    std::uint64_t              script_version{};
    std::uint64_t              manager_version{};
    std::weak_ptr<TextureData> cached;
  };

  std::uint64_t                                           sound_failures_{};
  ScriptValue                                             last_texture_key_;
  TexturePathEntry*                                       last_texture_path_{};
  std::uint64_t                                           mapTextureVersion_{1};
  std::map<std::u32string, TexturePathEntry, std::less<>> texturePaths_;
  std::map<std::wstring, runtime::Player>                 mapSoundPlayer_;
  std::map<std::wstring, typename Ports::MeshRef>         mapMesh_;

 public:
  enum {
    ID_INVALID       = -1,
    OBJ_INVALID      = -1,
    OBJ_PRIMITIVE_2D = 1,
    OBJ_SPRITE_2D,
    OBJ_SPRITE_LIST_2D,
    OBJ_PRIMITIVE_3D,
    OBJ_SPRITE_3D,
    OBJ_TRAJECTORY_3D,
    OBJ_SHADER,

    OBJ_MESH,
    OBJ_TEXT,
    OBJ_SOUND,

    OBJ_FILE_TEXT,
    OBJ_FILE_BINARY,

    CODE_ACP  = 0,
    CODE_UTF8 = 65001,
    CODE_UTF16LE,
    CODE_UTF16BE,
  };

  enum class Transform : std::uint8_t { position, angle, scale };

  template<Transform part, auto axis>
  float render_component(int id) {
    auto& manager = host().Objects();
    float result  = 0;
    if (manager.Sprite(id)) {
      auto const row     = manager.Index(id);
      auto&      columns = manager.sprites_;
      if constexpr (part == Transform::position) result = columns.position[row].*axis;
      if constexpr (part == Transform::angle) result = columns.angle[row].*axis;
      if constexpr (part == Transform::scale) result = columns.scale[row].*axis;
    } else if (manager.Body(id)) {
      auto const row     = manager.Index(id);
      auto&      columns = manager.DrawData(id);
      if constexpr (part == Transform::position) {
        if constexpr (axis == &math::Vec3::z) result = columns.z[row];
        else result = float(manager.BodyAxis(id, axis == &math::Vec3::y));
      }
      if constexpr (part == Transform::angle) result = columns.angle[row].*axis;
      if constexpr (part == Transform::scale) result = columns.scale[row].*axis;
    } else if (auto* obj = manager.RenderAt(id)) {
      if constexpr (part == Transform::position) result = obj->GetPosition().*axis;
      if constexpr (part == Transform::angle) result = obj->GetAngle().*axis;
      if constexpr (part == Transform::scale) result = obj->GetScale().*axis;
    }
    return result;
  }

  float Func_ObjRender_GetX(int id) { return render_component<Transform::position, &math::Vec3::x>(id); }

  float Func_ObjRender_GetY(int id) { return render_component<Transform::position, &math::Vec3::y>(id); }

  float Func_ObjRender_GetZ(int id) { return render_component<Transform::position, &math::Vec3::z>(id); }

  float Func_ObjRender_GetAngleX(int id) { return render_component<Transform::angle, &math::Vec3::x>(id); }

  float Func_ObjRender_GetAngleY(int id) { return render_component<Transform::angle, &math::Vec3::y>(id); }

  float Func_ObjRender_GetAngleZ(int id) { return render_component<Transform::angle, &math::Vec3::z>(id); }

  float Func_ObjRender_GetScaleX(int id) { return render_component<Transform::scale, &math::Vec3::x>(id); }

  float Func_ObjRender_GetScaleY(int id) { return render_component<Transform::scale, &math::Vec3::y>(id); }

  float Func_ObjRender_GetScaleZ(int id) { return render_component<Transform::scale, &math::Vec3::z>(id); }

  void clear_resources() {
    mapTexture_.clear();
    ++mapTextureVersion_;
    last_texture_path_ = nullptr;
    last_texture_key_  = {};
    texturePaths_.clear();
    mapMesh_.clear();

    for (auto& [path, player]: mapSoundPlayer_) {
      if (host().GetObjectManager() != nullptr) host().Objects().DeleteReservedSound(player);
      if (!player->Delete()) ++sound_failures_;
    }
    mapSoundPlayer_.clear();
  }

  typename Ports::TextureRef find_texture(std::wstring const& name) {
    typename Ports::TextureRef res;
    if (auto it = mapTexture_.find(name); it != mapTexture_.end()) res = it->second;
    return res;
  }

  bool Func_InstallFont(std::wstring path) {
    if (path.empty() || !ports.fonts) return false;
    return ports.fonts->AddFontFromFile(std::move(path));
  }

  bool Func_LoadSound(std::wstring path) {
    if (path.empty()) return false;
    path = PathProperty::GetUnique(std::move(path));
    if (mapSoundPlayer_.contains(path)) return true;
    if (!ports.sounds) return false;
    auto player = ports.sounds->GetPlayer(path, true);
    if (player != nullptr) mapSoundPlayer_[path] = player;
    return player != nullptr;
  }

  void Func_RemoveSound(std::wstring path) {
    if (path.empty()) return;
    auto it = mapSoundPlayer_.find(PathProperty::GetUnique(std::move(path)));
    if (it == mapSoundPlayer_.end()) return;
    if (host().GetObjectManager() != nullptr) host().Objects().DeleteReservedSound(it->second);
    if (!it->second->Delete()) ++sound_failures_;
    mapSoundPlayer_.erase(it);
  }

  struct PlayBGMArgs {
    using Signature = Parameters<std::wstring, double, double>;
    std::wstring path{};
    double       loopStart{};
    double       loopEnd{};
  };

  void Func_PlayBGM(PlayBGMArgs params) {
    auto& [path, loopStart, loopEnd] = params;
    if (path.empty()) return;
    auto it = mapSoundPlayer_.find(PathProperty::GetUnique(std::move(path)));
    if (it == mapSoundPlayer_.end()) return;
    auto player = it->second;
    if (!player->SetSoundDivision(0)) ++sound_failures_;

    SoundPlayer::PlayStyle style;
    style.SetLoopEnable(true);
    style.SetLoopStartTime(loopStart);
    style.SetLoopEndTime(loopEnd);
    host().Objects().ReserveSound(player, style);
  }

  void Func_PlaySE(std::wstring path) {
    if (path.empty()) return;
    auto it = mapSoundPlayer_.find(PathProperty::GetUnique(std::move(path)));
    if (it == mapSoundPlayer_.end()) return;
    auto player = it->second;
    if (!player->SetSoundDivision(1)) ++sound_failures_;

    SoundPlayer::PlayStyle style;
    style.SetLoopEnable(false);
    host().Objects().ReserveSound(player, style);
  }

  void Func_StopSound(std::wstring path) {
    if (path.empty()) return;
    auto it = mapSoundPlayer_.find(PathProperty::GetUnique(std::move(path)));
    if (it == mapSoundPlayer_.end()) return;
    auto player = it->second;
    host().Objects().DeleteReservedSound(player);
    if (!player->Stop()) ++sound_failures_;
  }

  double Func_GetKeyState(int key) { return ports.services.input ? ports.services.input->key(key) : 0; }

  double Func_GetMouseX() {
    auto* graphics = ports.graphics;
    if (!graphics) return 0;
    double res = graphics->GetMousePosition().x;
    return res;
  }

  double Func_GetMouseY() {
    auto* graphics = ports.graphics;
    if (!graphics) return 0;
    double res = graphics->GetMousePosition().y;
    return res;
  }

  double Func_GetMouseMoveZ() {
    auto* input = ports.services.input;
    return input && input->state ? input->motion(input->state->mouse_motion().wheel) : 0;
  }

  double Func_GetMouseState(double button) {
    return ports.services.input ? ports.services.input->button(number<int>(button)) : 0;
  }

  double Func_GetVirtualKeyState(double key) {
    double res   = 0;
    auto*  input = ports.keys;
    if (input != nullptr) {
      int id = number<int>(key);
      res    = input->GetVirtualKeyState(id);
    }
    return res;
  }

  void Func_SetVirtualKeyState(double key, double input_state) {
    auto* input = ports.keys;
    if (input != nullptr) {
      int  id    = number<int>(key);
      int  state = number<int>(input_state);
      auto vkey  = input->GetVirtualKey(id);
      if (vkey != nullptr) { vkey->SetKeyState(state); }
    }
  }

  int Func_GetScreenWidth() {
    auto* graphics = ports.graphics;
    if (!graphics) return 0;
    int res = graphics->GetScreenWidth();
    return res;
  }

  int Func_GetScreenHeight() {
    auto* graphics = ports.graphics;
    if (!graphics) return 0;
    int res = graphics->GetScreenHeight();
    return res;
  }

  bool Func_LoadTexture(std::wstring path) {
    if (path.empty()) return false;
    path = PathProperty::GetUnique(std::move(path));
    if (mapTexture_.contains(path)) return true;
    typename Ports::TextureRef texture = dx_texture(ports, {});
    if (!texture->CreateFromFile(path)) return false;
    mapTexture_[path] = texture;
    ++mapTextureVersion_;
    return true;
  }

  bool Func_LoadTextureInLoadThread(std::wstring path) {
    if (path.empty()) return false;
    path = PathProperty::GetUnique(std::move(path));
    if (mapTexture_.contains(path)) return true;
    typename Ports::TextureRef texture = dx_texture(ports, {});
    if (texture->CreateFromFileInLoadThread(path)) {
      mapTexture_[path] = texture;
      ++mapTextureVersion_;
    }
    return true;
  }

  void Func_RemoveTexture(std::wstring path) {
    if (path.empty()) return;
    path = PathProperty::GetUnique(std::move(path));
    if (mapTexture_.erase(path)) ++mapTextureVersion_;
  }

  double Func_GetTextureWidth(std::wstring path) {
    if (path.empty() || !ports.textures) return 0;
    auto data = ports.textures->GetTextureData(PathProperty::GetUnique(std::move(path)));
    return data != nullptr ? data->GetImageInfo().Width : 0;
  }

  double Func_GetTextureHeight(std::wstring path) {
    if (path.empty() || !ports.textures) return 0;
    auto data = ports.textures->GetTextureData(PathProperty::GetUnique(std::move(path)));
    return data != nullptr ? data->GetImageInfo().Height : 0;
  }

  void Func_SetFogEnable(bool bEnable) { host().Objects().SetFogParam(bEnable, 0, 0, 0); }

  void Func_SetFogParam(double start, double end, int r, int g, int b) {
    std::uint32_t color = argb(255, r, g, b);
    host().Objects().SetFogParam(true, color, number<float>(start), number<float>(end));
  }

  bool Func_CreateRenderTarget(std::wstring name) {
    bool res = true;

    if (mapTexture_.find(name) == mapTexture_.end()) {
      typename Ports::TextureRef texture = dx_texture(ports, {});
      res                                = texture->CreateRenderTarget(name);
      if (res) {
        mapTexture_[name] = texture;
        ++mapTextureVersion_;
      }
    }
    return res;
  }

  void Func_SetRenderTarget(std::wstring name) {
    if (!ports.graphics || !ports.textures) return;
    auto* textureManager = ports.textures;

    typename Ports::TextureRef texture = find_texture(name);
    if (texture == nullptr) texture = textureManager->GetTexture(name);
    if (texture == nullptr) return;

    auto*                      graphics = ports.graphics;
    typename Ports::TextureRef current  = graphics->GetRenderTarget();
    if (!graphics->rendering()) return;
    graphics->SetRenderTarget(texture);
    graphics->ClearRenderTarget();
    graphics->SetRenderTarget(current);
  }

  std::wstring Func_GetTransitionRenderTargetName() {
    std::wstring res = L"__RENDERTARGET_TRANSITION__";
    return res;
  }

  struct SaveRenderedTextureA1Args {
    using Signature = Parameters<std::wstring, std::wstring>;
    std::wstring nameTexture{};
    std::wstring path{};
  };

  void Func_SaveRenderedTextureA1(SaveRenderedTextureA1Args params) {
    auto& [nameTexture, path] = params;
    if (path.empty()) return;
    path = PathProperty::GetUnique(path);

    if (!ports.graphics || !ports.textures) return;
    auto* textureManager = ports.textures;
    auto* graphics       = ports.graphics;

    typename Ports::TextureRef texture = find_texture(nameTexture);
    if (texture == nullptr) texture = textureManager->GetTexture(nameTexture);

    if (texture != nullptr) {
      std::wstring dir = PathProperty::GetFileDirectory(path);
      if (!dx_directory(ports, dir)) return;

      RECT rect = {0, 0, graphics->GetScreenWidth(), graphics->GetScreenHeight()};
      ports.graphics->save_surface(dx_pointer(ports, texture), path, &rect);
    }
  }

  struct SaveRenderedTextureA2Args {
    using Signature = Parameters<std::wstring, std::wstring, int, int, int, int>;
    std::wstring nameTexture{};
    std::wstring path{};
    int          rcLeft{};
    int          rcTop{};
    int          rcRight{};
    int          rcBottom{};
  };

  void Func_SaveRenderedTextureA2(SaveRenderedTextureA2Args params) {
    auto& [nameTexture, path, rcLeft, rcTop, rcRight, rcBottom] = params;
    if (path.empty()) return;
    path = PathProperty::GetUnique(path);

    if (!ports.graphics || !ports.textures) return;
    auto* textureManager = ports.textures;
    auto* graphics       = ports.graphics;

    typename Ports::TextureRef texture = find_texture(nameTexture);
    if (texture == nullptr) texture = textureManager->GetTexture(nameTexture);
    if (texture != nullptr) {
      std::wstring dir = PathProperty::GetFileDirectory(path);
      if (!dx_directory(ports, dir)) return;

      RECT rect = {rcLeft, rcTop, rcRight, rcBottom};
      ports.graphics->save_surface(dx_pointer(ports, texture), path, &rect);
    }
  }

  struct IsPixelShaderSupportedArgs {
    using Signature = Parameters<double, double>;
    double major_version{};
    double minor_version{};
  };

  bool Func_IsPixelShaderSupported(IsPixelShaderSupportedArgs params) {
    auto& [major_version, minor_version] = params;
    int major                            = number<int>(major_version + 0.5);
    int minor                            = number<int>(minor_version + 0.5);

    auto* graphics = ports.graphics;
    if (!graphics) return false;
    bool res = graphics->IsPixelShaderSupported(major, minor);
    return res;
  }

  struct SetShaderArgs {
    using Signature = Parameters<int, double, double>;
    int    id{};
    double min{};
    double max{};
  };

  void Func_SetShader(SetShaderArgs params) {
    auto& [id, min, max] = params;
    if (!host().Objects().Renderable(id)) return;

    typename Ports::ShaderRef shader = host().Objects().ShaderAt(id);

    auto objectManager = host().GetObjectManager();
    objectManager->SetShader(shader, min, max);
  }

  void Func_SetShaderI(int id, double first, double last) {
    if (!host().Objects().Renderable(id)) return;

    typename Ports::ShaderRef shader = host().Objects().ShaderAt(id);

    int size = host().Objects().GetRenderBucketCapacity();
    int min  = number<int>(first + 0.5);
    int max  = number<int>(last + 0.5);

    double priMin = static_cast<double>(min) / std::max(1, size - 1);
    double priMax = static_cast<double>(max) / std::max(1, size - 1);

    auto objectManager = host().GetObjectManager();
    objectManager->SetShader(shader, priMin, priMax);
  }

  void Func_ResetShader(double min, double max) {
    typename Ports::ShaderRef shader = nullptr;

    auto objectManager = host().GetObjectManager();
    objectManager->SetShader(shader, min, max);
  }

  void Func_ResetShaderI(double first, double last) {
    typename Ports::ShaderRef shader = nullptr;

    int size = host().Objects().GetRenderBucketCapacity();
    int min  = number<int>(first + 0.5);
    int max  = number<int>(last + 0.5);

    double priMin = static_cast<double>(min) / std::max(1, size - 1);
    double priMax = static_cast<double>(max) / std::max(1, size - 1);

    auto objectManager = host().GetObjectManager();
    objectManager->SetShader(shader, priMin, priMax);
  }

  void Func_SetCameraFocusX(double setting) {
    if (!ports.services.camera) return;
    float x                       = number<float>(setting);
    ports.services.camera->pos_.x = x;
  }

  void Func_SetCameraFocusY(double setting) {
    if (!ports.services.camera) return;
    float y                       = number<float>(setting);
    ports.services.camera->pos_.y = y;
  }

  void Func_SetCameraFocusZ(double setting) {
    if (!ports.services.camera) return;
    float z                       = number<float>(setting);
    ports.services.camera->pos_.z = z;
  }

  struct SetCameraFocusXYZArgs {
    using Signature = Parameters<float, float, float>;
    float x{};
    float y{};
    float z{};
  };

  void Func_SetCameraFocusXYZ(SetCameraFocusXYZArgs params) {
    if (!ports.services.camera) return;
    auto& [x, y, z]               = params;
    ports.services.camera->pos_.x = x;
    ports.services.camera->pos_.y = y;
    ports.services.camera->pos_.z = z;
  }

  void Func_SetCameraRadius(double setting) {
    if (!ports.services.camera) return;
    float r                        = number<float>(setting);
    ports.services.camera->radius_ = r;
  }

  void Func_SetCameraAzimuthAngle(double setting) {
    if (!ports.services.camera) return;
    float angle                          = number<float>(setting);
    ports.services.camera->angleAzimuth_ = angle;
  }

  void Func_SetCameraElevationAngle(double setting) {
    if (!ports.services.camera) return;
    float angle                            = number<float>(setting);
    ports.services.camera->angleElevation_ = angle;
  }

  void Func_SetCameraYaw(double setting) {
    if (!ports.services.camera) return;
    float angle                 = number<float>(setting);
    ports.services.camera->yaw_ = angle;
  }

  void Func_SetCameraPitch(double setting) {
    if (!ports.services.camera) return;
    float angle                   = number<float>(setting);
    ports.services.camera->pitch_ = angle;
  }

  void Func_SetCameraRoll(double setting) {
    if (!ports.services.camera) return;
    float angle                  = number<float>(setting);
    ports.services.camera->roll_ = angle;
  }

  double Func_GetCameraX() {
    if (!ports.services.camera) return 0;
    double res = ports.services.camera->position().x;
    return res;
  }

  double Func_GetCameraY() {
    if (!ports.services.camera) return 0;
    double res = ports.services.camera->position().y;
    return res;
  }

  double Func_GetCameraZ() {
    if (!ports.services.camera) return 0;
    double res = ports.services.camera->position().z;
    return res;
  }

  double Func_GetCameraFocusX() {
    if (!ports.services.camera) return 0;
    double res = ports.services.camera->pos_.x;
    return res;
  }

  double Func_GetCameraFocusY() {
    if (!ports.services.camera) return 0;
    double res = ports.services.camera->pos_.y;
    return res;
  }

  double Func_GetCameraFocusZ() {
    if (!ports.services.camera) return 0;
    double res = ports.services.camera->pos_.z;
    return res;
  }

  double Func_GetCameraRadius() {
    if (!ports.services.camera) return 0;
    double res = ports.services.camera->radius_;
    return res;
  }

  double Func_GetCameraAzimuthAngle() {
    if (!ports.services.camera) return 0;
    double res = ports.services.camera->angleAzimuth_;
    return res;
  }

  double Func_GetCameraElevationAngle() {
    if (!ports.services.camera) return 0;
    double res = ports.services.camera->angleElevation_;
    return res;
  }

  double Func_GetCameraYaw() {
    if (!ports.services.camera) return 0;
    double res = ports.services.camera->yaw_;
    return res;
  }

  double Func_GetCameraPitch() {
    if (!ports.services.camera) return 0;
    double res = ports.services.camera->pitch_;
    return res;
  }

  double Func_GetCameraRoll() {
    if (!ports.services.camera) return 0;
    double res = ports.services.camera->roll_;
    return res;
  }

  void Func_SetCameraPerspectiveClip(double clipNear, double clipFar) {
    if (!ports.services.camera || !ports.services.graphics) return;
    int width  = ports.services.graphics->width;
    int height = ports.services.graphics->height;

    if (width <= 0 || height <= 0 || clipFar == clipNear) return;
    ports.services.camera->set_projection(
      number<float>(width), number<float>(height), number<float>(clipNear), number<float>(clipFar)
    );
  }

  void Func_Set2DCameraFocusX(double setting) {
    if (!ports.services.camera2d) return;
    float x                         = number<float>(setting);
    ports.services.camera2d->pos_.x = x;
  }

  void Func_Set2DCameraFocusY(double setting) {
    if (!ports.services.camera2d) return;
    float y                         = number<float>(setting);
    ports.services.camera2d->pos_.y = y;
  }

  void Func_Set2DCameraAngleZ(double setting) {
    if (!ports.services.camera2d) return;
    float angle                      = number<float>(setting);
    ports.services.camera2d->angleZ_ = angle;
  }

  void Func_Set2DCameraRatio(double setting) {
    if (!ports.services.camera2d) return;
    float ratio                      = number<float>(setting);
    ports.services.camera2d->ratioX_ = ports.services.camera2d->ratioY_ = ratio;
  }

  void Func_Set2DCameraRatioX(double setting) {
    if (!ports.services.camera2d) return;
    float ratio                      = number<float>(setting);
    ports.services.camera2d->ratioX_ = ratio;
  }

  void Func_Set2DCameraRatioY(double setting) {
    if (!ports.services.camera2d) return;
    float ratio                      = number<float>(setting);
    ports.services.camera2d->ratioY_ = ratio;
  }

  void Func_Reset2DCamera() {
    if (ports.graphics) ports.graphics->GetCamera2D()->Reset();
  }

  double Func_Get2DCameraX() {
    if (!ports.services.camera2d) return 0;
    double res = ports.services.camera2d->pos_.x;
    return res;
  }

  double Func_Get2DCameraY() {
    if (!ports.services.camera2d) return 0;
    double res = ports.services.camera2d->pos_.y;
    return res;
  }

  double Func_Get2DCameraAngleZ() {
    if (!ports.services.camera2d) return 0;
    double res = ports.services.camera2d->angleZ_;
    return res;
  }

  double Func_Get2DCameraRatio() {
    if (!ports.services.camera2d) return 0;
    double res = std::max(ports.services.camera2d->ratioX_, ports.services.camera2d->ratioY_);
    return res;
  }

  double Func_Get2DCameraRatioX() {
    if (!ports.services.camera2d) return 0;
    double res = ports.services.camera2d->ratioX_;
    return res;
  }

  double Func_Get2DCameraRatioY() {
    if (!ports.services.camera2d) return 0;
    double res = ports.services.camera2d->ratioY_;
    return res;
  }

  double Func_GetObjectDistance(int id1, int id2) {
    math::Vec3 p1{};
    if (!host().Objects().Position(id1, p1)) return -1.0;

    math::Vec3 p2{};
    if (!host().Objects().Position(id2, p2)) return -1.0;

    int tx = number<int>(p1.x - p2.x);
    int ty = number<int>(p1.y - p2.y);
    int tz = number<int>(p1.z - p2.z);

    double res = std::sqrt(square(tx) + square(ty) + square(tz));
    return res;
  }

  std::vector<double> Func_GetObject2dPosition(int id) {
    math::Vec3 pos{};
    if (!host().Objects().Position(id, pos)) {
      host().RaiseError(L"error invalid object");
      return {};
    }

    auto* graphics = ports.graphics;
    if (!graphics) return {};
    auto camera = graphics->GetCamera();
    if (camera == nullptr) return {};

    math::Vec2          point = camera->TransformCoordinateTo2D(pos);
    std::vector<double> listRes;
    listRes.push_back(point.x);
    listRes.push_back(point.y);

    return listRes;
  }

  std::vector<double> Func_Get2dPosition(double px, double py, double pz) {
    math::Vec3 pos(number<float>(px), number<float>(py), number<float>(pz));

    auto* graphics = ports.graphics;
    if (!graphics) return {};
    auto camera = graphics->GetCamera();
    if (camera == nullptr) return {};
    math::Vec2          point = camera->TransformCoordinateTo2D(pos);
    std::vector<double> listRes;
    listRes.push_back(point.x);
    listRes.push_back(point.y);

    return listRes;
  }

  void Func_Obj_Delete(int id) {
    if (!host().CheckRunInMainThread()) return;
    host().DeleteObject(id);
  }

  bool Func_Obj_IsDeleted(int id) {
    auto& manager = host().Objects();
    return bool(!manager.Exists(id));
  }

  void Func_Obj_SetVisible(int id, bool visible) {
    auto& manager = host().Objects();
    if (manager.Sprite(id)) manager.sprites_.visible[manager.Index(id)] = visible;
    else if (manager.Body(id)) manager.DrawData(id).flags[manager.Index(id)].visible = visible;
    else if (auto* obj = manager.GetObjectPointer(id)) obj->bVisible_ = visible;
  }

  bool Func_Obj_IsVisible(int id) {
    auto& manager = host().Objects();
    return bool(
      manager.Sprite(id) ? manager.sprites_.visible[manager.Index(id)]
      : manager.Body(id) ? manager.DrawData(id).flags[manager.Index(id)].visible
                         : manager.Exists(id) && manager.GetObjectPointer(id)->IsVisible()
    );
  }

  struct Obj_SetRenderPriorityArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double priority{};
  };

  void Func_Obj_SetRenderPriority(Obj_SetRenderPriorityArgs params) {
    auto& [id, priority] = params;
    auto& manager        = host().Objects();
    auto  pri            = std::clamp(priority, 0., 1.);
    if (manager.Sprite(id)) manager.sprites_.priority[manager.Index(id)] = pri;
    else if (manager.Body(id)) manager.DrawData(id).priority[manager.Index(id)] = pri;
    else if (auto* obj = manager.GetObjectPointer(id)) obj->SetRenderPriority(pri);
  }

  struct Obj_SetRenderPriorityIArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double priority{};
  };

  void Func_Obj_SetRenderPriorityI(Obj_SetRenderPriorityIArgs params) {
    auto& [id, priority] = params;
    auto& manager        = host().Objects();
    auto  pri =
      std::clamp(double(number<int>(priority + .5)) / std::max(1, manager.GetRenderBucketCapacity() - 1), 0., 1.);
    if (manager.Sprite(id)) manager.sprites_.priority[manager.Index(id)] = pri;
    else if (manager.Body(id)) manager.DrawData(id).priority[manager.Index(id)] = pri;
    else if (auto* obj = manager.GetObjectPointer(id)) obj->SetRenderPriority(pri);
  }

  double Func_Obj_GetRenderPriority(int id) {
    auto& manager = host().Objects();
    auto  pri     = manager.Sprite(id) ? manager.sprites_.priority[manager.Index(id)]
                  : manager.Body(id)   ? manager.DrawData(id).priority[manager.Index(id)]
                  : manager.Exists(id) ? manager.GetObjectPointer(id)->GetRenderPriority()
                                       : 0.;
    return double(pri);
  }

  double Func_Obj_GetRenderPriorityI(int id) {
    auto& manager = host().Objects();
    auto  pri     = manager.Sprite(id) ? manager.sprites_.priority[manager.Index(id)]
                  : manager.Body(id)   ? manager.DrawData(id).priority[manager.Index(id)]
                  : manager.Exists(id) ? manager.GetObjectPointer(id)->GetRenderPriority()
                                       : 0.;
    return double(number<int>(pri * (manager.GetRenderBucketCapacity() - 1) + .5));
  }

  static auto property_key(VirtualMachine& machine, DxScriptObjectManager& manager, ScriptValue const& name) {
    auto& store = manager.properties_;
    return machine.data_sites()[0].property(name, store.epoch, [&] {
      auto view = name.points();
      if (!view.empty()) return store.intern(view);
      return store.intern(engine::text::to_utf32(name.as_string()).value_or(U""));
    });
  }

  enum class PropertyOp : std::uint8_t { read, fallback, write, erase, exists };

  ScriptValue property(
    VirtualMachine&        vm,
    DxScriptObjectManager& objects,
    int                    id,
    ScriptValue const&     name,
    PropertyOp             op,
    ScriptValue const*     data = nullptr
  ) {
    if (!objects.Exists(id)) return op == PropertyOp::fallback && data ? *data : ScriptValue{};
    auto& head  = objects.Props(id);
    auto& store = objects.properties_;
    auto  key   = property_key(vm, objects, name);
    if (op == PropertyOp::erase) {
      store.erase({head, key});
      return {};
    }
    auto* found = store.locate(head, key, op == PropertyOp::write);
    if (op == PropertyOp::exists) return ScriptValue(vm.get_engine()->get_boolean_type(), bool(found));
    if (op == PropertyOp::write && found && data) {
      *found = *data;
      return {};
    }
    return found ? *found : op == PropertyOp::fallback && data ? *data : ScriptValue{};
  }

  ScriptValue Func_Obj_GetValue(VirtualMachine& vm, int id, ScriptValue const& key) {
    return property(vm, host().Objects(), id, key, PropertyOp::read);
  }

  ScriptValue Func_Obj_GetValueD(VirtualMachine& vm, int id, ScriptValue const& key, ScriptValue const& data) {
    return property(vm, host().Objects(), id, key, PropertyOp::fallback, &data);
  }

  void Func_Obj_SetValue(VirtualMachine& vm, int id, ScriptValue const& key, ScriptValue const& data) {
    property(vm, host().Objects(), id, key, PropertyOp::write, &data);
  }

  void Func_Obj_DeleteValue(VirtualMachine& vm, int id, ScriptValue const& key) {
    property(vm, host().Objects(), id, key, PropertyOp::erase);
  }

  ScriptValue Func_Obj_IsValueExists(VirtualMachine& vm, int id, ScriptValue const& key) {
    return property(vm, host().Objects(), id, key, PropertyOp::exists);
  }

  double Func_Obj_GetType(int id) {
    auto& manager = host().Objects();
    return double(
      manager.Sprite(id)   ? OBJ_SPRITE_2D
      : manager.Shot(id)   ? manager.shot_type(id)
      : manager.Body(id)   ? manager.item_code
      : manager.Exists(id) ? manager.GetObjectPointer(id)->GetObjectType()
                           : OBJ_INVALID
    );
  }

  void Func_ObjRender_SetX(int id, double setting) {
    auto& manager = host().Objects();
    if (manager.Sprite(id)) manager.sprites_.position[manager.Index(id)].x = number<float>(setting);
    else if (manager.Body(id)) manager.BodyAxis(id, false, setting);
    else if (auto* obj = manager.RenderAt(id)) { obj->SetX(setting); }
  }

  void Func_ObjRender_SetY(int id, double setting) {
    auto& manager = host().Objects();
    if (manager.Sprite(id)) manager.sprites_.position[manager.Index(id)].y = number<float>(setting);
    else if (manager.Body(id)) manager.BodyAxis(id, true, setting);
    else if (auto* obj = manager.RenderAt(id)) { obj->SetY(setting); }
  }

  void Func_ObjRender_SetZ(int id, double setting) {
    auto& manager = host().Objects();
    if (manager.Sprite(id)) manager.sprites_.position[manager.Index(id)].z = number<float>(setting);
    else if (manager.Body(id)) manager.DrawData(id).z[manager.Index(id)] = number<float>(setting);
    else if (auto* obj = manager.RenderAt(id)) { obj->SetZ(setting); }
  }

  void Func_ObjRender_SetPosition(int id, double x, double y, double z) {
    auto& manager = host().Objects();
    if (manager.Sprite(id))
      manager.sprites_.position[manager.Index(id)] = math::Vec3(number<float>(x), number<float>(y), number<float>(z));
    else if (manager.Body(id)) {
      auto i = manager.Index(id);
      manager.BodyAxis(id, false, x);
      manager.BodyAxis(id, true, y);
      manager.DrawData(id).z[i] = number<float>(z);
    } else if (auto* obj = manager.RenderAt(id)) {
      obj->SetX(x);
      obj->SetY(y);
      obj->SetZ(z);
    }
  }

  void Func_ObjRender_SetAngleX(int id, double setting) {
    auto& manager = host().Objects();
    if (manager.Sprite(id)) manager.sprites_.angle[manager.Index(id)].x = number<float>(setting);
    else if (manager.Body(id)) manager.DrawData(id).angle[manager.Index(id)].x = number<float>(setting);
    else if (auto* obj = manager.RenderAt(id)) { obj->SetAngleX(setting); }
  }

  void Func_ObjRender_SetAngleY(int id, double setting) {
    auto& manager = host().Objects();
    if (manager.Sprite(id)) manager.sprites_.angle[manager.Index(id)].y = number<float>(setting);
    else if (manager.Body(id)) manager.DrawData(id).angle[manager.Index(id)].y = number<float>(setting);
    else if (auto* obj = manager.RenderAt(id)) { obj->SetAngleY(setting); }
  }

  void Func_ObjRender_SetAngleZ(int id, double setting) {
    auto& manager = host().Objects();
    if (manager.Sprite(id)) manager.sprites_.angle[manager.Index(id)].z = number<float>(setting);
    else if (manager.Body(id)) manager.DrawData(id).angle[manager.Index(id)].z = number<float>(setting);
    else if (auto* obj = manager.RenderAt(id)) { obj->SetAngleZ(setting); }
  }

  void Func_ObjRender_SetAngleXYZ(int id, double x, double y, double z) {
    auto& manager = host().Objects();
    if (manager.Sprite(id))
      manager.sprites_.angle[manager.Index(id)] = math::Vec3(number<float>(x), number<float>(y), number<float>(z));
    else if (manager.Body(id))
      manager.DrawData(id).angle[manager.Index(id)] = math::Vec3(number<float>(x), number<float>(y), number<float>(z));
    else if (auto* obj = manager.RenderAt(id)) {
      obj->SetAngleX(x);
      obj->SetAngleY(y);
      obj->SetAngleZ(z);
    }
  }

  void Func_ObjRender_SetScaleX(int id, double setting) {
    auto& manager = host().Objects();
    if (manager.Sprite(id)) manager.sprites_.scale[manager.Index(id)].x = number<float>(setting);
    else if (manager.Body(id)) manager.DrawData(id).scale[manager.Index(id)].x = number<float>(setting);
    else if (auto* obj = manager.RenderAt(id)) { obj->SetScaleX(setting); }
  }

  void Func_ObjRender_SetScaleY(int id, double setting) {
    auto& manager = host().Objects();
    if (manager.Sprite(id)) manager.sprites_.scale[manager.Index(id)].y = number<float>(setting);
    else if (manager.Body(id)) manager.DrawData(id).scale[manager.Index(id)].y = number<float>(setting);
    else if (auto* obj = manager.RenderAt(id)) { obj->SetScaleY(setting); }
  }

  void Func_ObjRender_SetScaleZ(int id, double setting) {
    auto& manager = host().Objects();
    if (manager.Sprite(id)) manager.sprites_.scale[manager.Index(id)].z = number<float>(setting);
    else if (manager.Body(id)) manager.DrawData(id).scale[manager.Index(id)].z = number<float>(setting);
    else if (auto* obj = manager.RenderAt(id)) { obj->SetScaleZ(setting); }
  }

  void Func_ObjRender_SetScaleXYZ(int id, double x, double y, double z) {
    auto& manager = host().Objects();
    if (manager.Sprite(id))
      manager.sprites_.scale[manager.Index(id)] = math::Vec3(number<float>(x), number<float>(y), number<float>(z));
    else if (manager.Body(id))
      manager.DrawData(id).scale[manager.Index(id)] = math::Vec3(number<float>(x), number<float>(y), number<float>(z));
    else if (auto* obj = manager.RenderAt(id)) {
      obj->SetScaleX(x);
      obj->SetScaleY(y);
      obj->SetScaleZ(z);
    }
  }

  struct ObjRender_SetColorArgs {
    using Signature = Parameters<int, int, int, int>;
    int id{};
    int red{};
    int green{};
    int blue{};
  };

  void Func_ObjRender_SetColor(ObjRender_SetColorArgs params) {
    auto& [id, red, green, blue] = params;
    auto&      manager           = host().Objects();
    auto const slot              = manager.Resolve(id);
    if (slot.kind() == engine::world::Kind::sprite) manager.Row(slot).SetColor(red, green, blue);
    else if (slot.body()) {
      std::uint32_t v         = manager.BodyColor(slot);
      manager.BodyColor(slot) = session::set_color_b(session::set_color_g(session::set_color_r(v, red), green), blue);
    } else if (auto* render = manager.RenderAt(id)) render->SetColor(red, green, blue);
  }

  struct ObjRender_SetColorHSVArgs {
    using Signature = Parameters<int, int, int, int>;
    int id{};
    int hue{};
    int saturation{};
    int brightness{};
  };

  void Func_ObjRender_SetColorHSV(ObjRender_SetColorHSVArgs params) {
    auto& [id, hue, saturation, brightness] = params;
    std::uint32_t color                     = 0xffffffffu;
    color                                   = session::hsv(color, {hue, saturation, brightness});
    Func_ObjRender_SetColor(
      {id, session::get_color_r(color), session::get_color_g(color), session::get_color_b(color)}
    );
  }

  struct ObjRender_SetAlphaArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int alpha{};
  };

  void Func_ObjRender_SetAlpha(ObjRender_SetAlphaArgs params) {
    auto& [id, alpha]  = params;
    auto&      manager = host().Objects();
    auto const slot    = manager.Resolve(id);
    if (slot.kind() == engine::world::Kind::sprite) manager.Row(slot).SetAlpha(alpha);
    else if (slot.body()) manager.BodyAlpha(slot, alpha);
    else if (auto* render = manager.RenderAt(id)) render->SetAlpha(alpha);
  }

  struct ObjRender_SetBlendTypeArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int blend{};
  };

  void Func_ObjRender_SetBlendType(ObjRender_SetBlendTypeArgs params) {
    auto& [id, blend]  = params;
    auto&      manager = host().Objects();
    auto const slot    = manager.Resolve(id);
    if (slot.kind() == engine::world::Kind::sprite) manager.sprites_.blend[slot.row] = blend;
    else if (slot.body()) manager.DrawData(slot).blend[slot.row] = blend;
    else if (auto* render = manager.RenderAt(id)) render->typeBlend_ = blend;
  }

  void Func_ObjRender_SetZWrite(int id, bool setting) {
    auto& manager = host().Objects();
    if (manager.Sprite(id)) manager.sprites_.flags[manager.Index(id)].z_write = setting;
    else if (manager.Body(id)) manager.DrawData(id).flags[manager.Index(id)].z_write = setting;
    else if (auto* render = manager.RenderAt(id)) render->bZWrite_ = setting;
  }

  void Func_ObjRender_SetZTest(int id, bool setting) {
    auto& manager = host().Objects();
    if (manager.Sprite(id)) manager.sprites_.flags[manager.Index(id)].z_test = setting;
    else if (manager.Body(id)) manager.DrawData(id).flags[manager.Index(id)].z_test = setting;
    else if (auto* render = manager.RenderAt(id)) render->bZTest_ = setting;
  }

  void Func_ObjRender_SetFogEnable(int id, bool setting) {
    auto& manager = host().Objects();
    if (manager.Sprite(id)) manager.sprites_.flags[manager.Index(id)].fog = setting;
    else if (manager.Body(id)) manager.DrawData(id).flags[manager.Index(id)].fog = setting;
    else if (auto* render = manager.RenderAt(id)) render->bFogEnable_ = setting;
  }

  void Func_ObjRender_SetCullingMode(int id, bool setting) {
    auto& manager = host().Objects();
    if (manager.Sprite(id)) manager.sprites_.flags[manager.Index(id)].cull = number<int>(setting);
    else if (manager.Body(id)) manager.DrawData(id).flags[manager.Index(id)].cull = number<int>(setting);
    else if (auto* render = manager.RenderAt(id)) render->modeCulling_ = number<int>(setting);
  }

  struct ObjRender_SetRalativeObjectArgs {
    using Signature = Parameters<int, int, std::wstring>;
    int          id{};
    int          idRelative{};
    std::wstring nameBone{};
  };

  void Func_ObjRender_SetRalativeObject(ObjRender_SetRalativeObjectArgs params) {
    auto& [id, idRelative, nameBone] = params;
    auto* obj                        = dx_cast<DxScriptRenderObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;

    obj->SetRelativeObject(idRelative, nameBone);
  }

  void Func_ObjRender_SetPermitCamera(int id, bool bEnable) {
    auto* obj2D   = dx_cast<DxScriptPrimitiveObject2D>(ports, host().GetObjectPointer(id));
    auto* objText = dx_cast<DxScriptTextObject>(ports, host().GetObjectPointer(id));
    if (host().Objects().Sprite(id)) host().Objects().sprites_.camera[host().Objects().Row(id).row] = bEnable;
    else if (obj2D != nullptr) obj2D->SetPermitCamera(bEnable);
    else if (objText != nullptr) objText->SetPermitCamera(bEnable);
  }

  double Func_ObjRender_GetBlendType(int id) {
    auto& manager = host().Objects();
    auto* obj     = manager.Sprite(id) ? nullptr : manager.GetObjectPointer(id);
    return double(
      manager.Sprite(id)         ? manager.sprites_.blend[manager.Index(id)]
      : manager.Body(id)         ? manager.DrawData(id).blend[manager.Index(id)]
      : obj && obj->RenderPart() ? obj->RenderPart()->GetBlendType()
                                 : 0
    );
  }

  int Func_ObjShader_Create() {
    if (!host().CheckRunInMainThread()) return ID_INVALID;
    typename Ports::template Entry<DxScriptShaderObject> obj = dx_create<DxScriptShaderObject>(ports);

    int id = ID_INVALID;
    if (obj != nullptr) {
      obj->requiresTick_ = false;
      obj->Initialize();
      obj->manager_ = std::addressof(host().Objects());
      id            = host().AddObject(obj);
    }
    return id;
  }

  bool Func_ObjShader_SetShaderF(int id, std::wstring path) {
    if (path.empty()) return false;
    if (!ports.shaders || !host().Objects().Renderable(id)) return false;

    bool res = false;
    path     = PathProperty::GetUnique(path);
    {
      typename Ports::ShaderRef shader = dx_shader(ports);
      if (shader == nullptr) return false;
      res = shader->CreateFromFile(path);
      host().Objects().SetObjectShader(id, shader);

      if (!res) {
        std::wstring error = ports.shaders->GetLastError();
        {
          host().RaiseError(error);
          return {};
        }
      }
    }
    return res;
  }

  bool Func_ObjShader_SetShaderO(int id1, int id2) {
    if (!host().Objects().Renderable(id1)) return false;

    typename Ports::ShaderRef shader = host().Objects().ShaderAt(id2);
    if (shader == nullptr) return false;
    host().Objects().SetObjectShader(id1, shader);
    return true;
  }

  void Func_ObjShader_ResetShader(int id) {
    if (!host().Objects().Renderable(id)) return;
    host().Objects().SetObjectShader(id, nullptr);
  }

  void Func_ObjShader_SetTechnique(int id, std::wstring const& technique) {
    typename Ports::ShaderRef shader = host().Objects().ShaderAt(id);
    if (shader == nullptr) return;

    std::string aPath = to_mbcs(technique);
    shader->SetTechnique(aPath);
  }

  void Func_ObjShader_SetMatrix(int id, std::wstring const& parameter, ScriptValue const& matrix_arg) {
    typename Ports::ShaderRef shader = host().Objects().ShaderAt(id);
    if (shader == nullptr) return;

    std::string         name    = to_mbcs(parameter);
    auto const&         sMatrix = matrix_arg;
    TypeData::type_kind kind    = sMatrix.get_type() ? sMatrix.get_type()->get_kind() : TypeData::tk_real;
    if (kind != TypeData::tk_array) return;
    auto arrayLength = sMatrix.length_as_array();
    if (arrayLength != 16) return;

    math::Mat4 matrix{};
    for (int iRow = 0; iRow < 4; iRow++) {
      for (int iCol = 0; iCol < 4; iCol++) {
        int         index      = iRow * 4 + iCol;
        ScriptValue arrayValue = sMatrix.index_as_array(index);
        float       fValue     = number<float>(arrayValue.as_real());
        matrix.m[iRow][iCol]   = fValue;
      }
    }
    shader->SetMatrix(name, matrix);
  }

  void Func_ObjShader_SetMatrixArray(int id, std::wstring const& parameter, ScriptValue const& matrices) {
    typename Ports::ShaderRef shader = host().Objects().ShaderAt(id);
    if (shader == nullptr) return;

    std::string         name  = to_mbcs(parameter);
    auto const&         array = matrices;
    TypeData::type_kind kind  = array.get_type() ? array.get_type()->get_kind() : TypeData::tk_real;
    if (kind != TypeData::tk_array) return;

    auto                    dataLength = array.length_as_array();
    std::vector<math::Mat4> listMatrix;
    for (unsigned iArray = 0; iArray < dataLength; iArray++) {
      ScriptValue sMatrix = array.index_as_array(iArray);
      if (!sMatrix.get_type() || sMatrix.get_type()->get_kind() != TypeData::tk_array) return;
      auto arrayLength = sMatrix.length_as_array();
      if (arrayLength != 16) return;

      math::Mat4 matrix{};
      for (int iRow = 0; iRow < 4; iRow++) {
        for (int iCol = 0; iCol < 4; iCol++) {
          int         index      = iRow * 4 + iCol;
          ScriptValue arrayValue = sMatrix.index_as_array(index);
          float       fValue     = number<float>(arrayValue.as_real());
          matrix.m[iRow][iCol]   = fValue;
        }
      }
      listMatrix.push_back(matrix);
    }
    shader->SetMatrixArray(name, listMatrix);
  }

  struct ObjShader_SetVectorArgs {
    using Signature = Parameters<int, std::wstring, double, double, double, double>;
    int          id{};
    std::wstring parameter{};
    double       x{};
    double       y{};
    double       z{};
    double       w{};
  };

  void Func_ObjShader_SetVector(ObjShader_SetVectorArgs params) {
    auto& [id, parameter, x, y, z, w] = params;
    typename Ports::ShaderRef shader  = host().Objects().ShaderAt(id);
    if (shader == nullptr) return;

    std::string name = to_mbcs(parameter);
    math::Vec4  vect4;
    vect4.x = number<float>(x);
    vect4.y = number<float>(y);
    vect4.z = number<float>(z);
    vect4.w = number<float>(w);
    shader->SetVector(name, vect4);
  }

  void Func_ObjShader_SetFloat(int id, std::wstring const& parameter, float vValue) {
    typename Ports::ShaderRef shader = host().Objects().ShaderAt(id);
    if (shader == nullptr) return;

    std::string name = to_mbcs(parameter);
    shader->SetFloat(name, vValue);
  }

  void Func_ObjShader_SetFloatArray(int id, std::wstring const& parameter, ScriptValue const& values) {
    typename Ports::ShaderRef shader = host().Objects().ShaderAt(id);
    if (shader == nullptr) return;

    std::string         name  = to_mbcs(parameter);
    auto const&         array = values;
    TypeData::type_kind kind  = array.get_type() ? array.get_type()->get_kind() : TypeData::tk_real;
    if (kind != TypeData::tk_array) return;

    auto               dataLength = array.length_as_array();
    std::vector<float> listFloat;
    for (unsigned iArray = 0; iArray < dataLength; iArray++) {
      ScriptValue aValue = array.index_as_array(iArray);
      float       fValue = number<float>(aValue.as_real());
      listFloat.push_back(fValue);
    }
    shader->SetFloatArray(name, listFloat);
  }

  struct ObjShader_SetTextureArgs {
    using Signature = Parameters<int, std::wstring, std::wstring>;
    int          id{};
    std::wstring parameter{};
    std::wstring path{};
  };

  void Func_ObjShader_SetTexture(ObjShader_SetTextureArgs params) {
    auto& [id, parameter, path]      = params;
    typename Ports::ShaderRef shader = host().Objects().ShaderAt(id);
    if (shader == nullptr) return;

    std::string name = to_mbcs(parameter);
    if (path.empty()) {
      shader->SetTexture(name, {});
      return;
    }
    path = PathProperty::GetUnique(path);

    if (auto it = mapTexture_.find(path); it != mapTexture_.end()) {
      shader->SetTexture(name, it->second);
    } else {
      typename Ports::TextureRef texture = dx_texture(ports, {});
      texture->CreateFromFile(path);
      shader->SetTexture(name, texture);
    }
  }

  int Func_ObjPrimitive_Create(int type) {
    if (!host().CheckRunInMainThread()) return ID_INVALID;
    typename Ports::template Entry<DxScriptPrimitiveObject> obj;
    auto create = [&]<class Object>() { obj = dx_create<Object>(ports); };
    if (type == OBJ_PRIMITIVE_2D) {
      create.template operator()<DxScriptPrimitiveObject2D>();
    } else if (type == OBJ_SPRITE_2D) {
      return host().Objects().AddSprite(host().GetScriptID());
    } else if (type == OBJ_SPRITE_LIST_2D) {
      create.template operator()<DxScriptSpriteListObject2D>();
    } else if (type == OBJ_PRIMITIVE_3D) {
      obj = dx_create<DxScriptPrimitiveObject3D>(ports);
    } else if (type == OBJ_SPRITE_3D) {
      obj = dx_create<DxScriptSpriteObject3D>(ports);
    } else if (type == OBJ_TRAJECTORY_3D) {
      obj = dx_create<DxScriptTrajectoryObject3D>(ports);
    }

    int id = ID_INVALID;
    if (obj != nullptr) {
      obj->requiresTick_ = type == OBJ_TRAJECTORY_3D;
      obj->Initialize();
      obj->manager_ = std::addressof(host().Objects());
      id            = host().AddObject(obj);
    }
    return id;
  }

  struct ObjPrimitive_SetPrimitiveTypeArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int primitive{};
  };

  void Func_ObjPrimitive_SetPrimitiveType(ObjPrimitive_SetPrimitiveTypeArgs params) {
    auto& [id, primitive] = params;
    auto& manager         = host().Objects();
    manager.Primitive(id, [&](auto* obj) { obj->SetPrimitiveType(primitive); });
  }

  struct ObjPrimitive_SetVertexCountArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int count{};
  };

  void Func_ObjPrimitive_SetVertexCount(ObjPrimitive_SetVertexCountArgs params) {
    auto& [id, count] = params;
    if (count < 0 || count > std::numeric_limits<int>::max() / static_cast<int>(sizeof(session::TransformedVertex)))
      return;
    auto& manager = host().Objects();
    manager.Primitive(id, [&](auto* obj) { obj->SetVertexCount(count); });
  }

  void Func_ObjPrimitive_SetTexture(int id, ScriptValue const& path) {
    auto&      manager = host().Objects();
    auto const slot    = manager.Resolve(id);
    if (slot.kind() == world::Kind::vacant || !ports.services.textures || !ports.textures) return;
    auto const token  = manager.world_.current(id);
    bool const sprite = slot.kind() == engine::world::Kind::sprite;
    auto*      base   = manager.Legacy(id, slot);
    auto*      prim   = base ? base->PrimPart() : nullptr;
    if (!sprite && !prim) return;
    auto assign = [&](std::shared_ptr<TextureData> data) {
      if (!manager.world_.valid(id, token)) return;
      if (sprite) manager.Row(manager.Resolve(id)).SetTextureData(std::move(data));
      else prim->SetTexture(dx_texture(ports, std::move(data)));
    };
    auto const   text = path.points();
    std::wstring raw;
    if (text.empty()) {
      raw = path.as_string();
      if (raw.empty()) {
        assign(sprite ? ports.services.textures->missing : std::shared_ptr<TextureData>{});
        return;
      }
    }
    auto&      mgr     = *ports.textures;
    auto const version = mgr.Version();
    auto       cached  = [&](TexturePathEntry const& entry) -> bool {
      if (entry.script_version != mapTextureVersion_ || entry.manager_version != version) return false;
      auto data = entry.cached.lock();
      if (!data) return false;
      assign(std::move(data));
      return true;
    };
    auto*& last = last_texture_path_;
    if (last && (last_texture_key_.shares(path) || last_texture_key_.points() == path.points()) && cached(*last))
      return;

    auto& paths = texturePaths_;
    auto  it    = paths.find(text);

    if (text.empty() || it == paths.end()) {
      if (paths.size() >= kMaxTexturePathCache) {
        last = nullptr;
        paths.clear();
      }
      it = paths
             .insert_or_assign(
               std::u32string(text), TexturePathEntry{text.empty() ? std::move(raw) : path.as_string(), {}, {}, {}, {}}
             )
             .first;
    }
    auto& entry       = it->second;
    last              = text.empty() ? nullptr : &entry;
    last_texture_key_ = last ? path : ScriptValue{};
    if (cached(entry)) return;

    auto& textures = mapTexture_;
    auto  found    = textures.find(entry.raw);
    if (found == textures.end()) {
      if (entry.canonical.empty()) entry.canonical = PathProperty::GetUnique(entry.raw);
      found = textures.find(entry.canonical);
    }
    auto data    = found != textures.end() ? found->second->SharedData() : mgr.AcquireCanonical(entry.canonical);
    entry.cached = data;
    entry.script_version = mapTextureVersion_;

    entry.manager_version = version;
    if (sprite && !data) data = ports.services.textures->missing;
    assign(std::move(data));
  }

  int Func_ObjPrimitive_GetVertexCount(int id) {
    auto& manager = host().Objects();
    int   count{};
    manager.Primitive(id, [&](auto* obj) { count = obj->GetVertexCount(); });
    return count;
  }

  struct ObjPrimitive_SetVertexPositionArgs {
    using Signature = Parameters<int, int, double, double, double>;
    int    id{};
    int    index{};
    double x{};
    double y{};
    double z{};
  };

  void Func_ObjPrimitive_SetVertexPosition(ObjPrimitive_SetVertexPositionArgs params) {
    auto& [id, index, x, y, z] = params;
    auto& manager              = host().Objects();
    manager.Primitive(id, [&](auto* obj) {
      obj->SetVertexPosition(index, number<float>(x), number<float>(y), number<float>(z));
    });
  }

  struct ObjPrimitive_SetVertexUVArgs {
    using Signature = Parameters<int, int, double, double>;
    int    id{};
    int    index{};
    double u{};
    double v{};
  };

  void Func_ObjPrimitive_SetVertexUV(ObjPrimitive_SetVertexUVArgs params) {
    auto& [id, index, u, v] = params;
    auto& manager           = host().Objects();
    manager.Primitive(id, [&](auto* obj) { obj->SetVertexUV(index, number<float>(u), number<float>(v)); });
  }

  struct ObjPrimitive_SetVertexUVTArgs {
    using Signature = Parameters<int, int, double, double>;
    int    id{};
    int    index{};
    double u{};
    double v{};
  };

  void Func_ObjPrimitive_SetVertexUVT(ObjPrimitive_SetVertexUVTArgs params) {
    auto& [id, index, u, v] = params;
    auto& manager           = host().Objects();
    manager.Primitive(id, [&](auto* obj) {
      auto t = obj->GetTexture();
      if (t != nullptr && t->GetWidth() > 0 && t->GetHeight() > 0)
        obj->SetVertexUV(index, number<float>(u / t->GetWidth()), number<float>(v / t->GetHeight()));
    });
  }

  struct ObjPrimitive_SetVertexColorArgs {
    using Signature = Parameters<int, int, int, int, int>;
    int id{};
    int index{};
    int red{};
    int green{};
    int blue{};
  };

  void Func_ObjPrimitive_SetVertexColor(ObjPrimitive_SetVertexColorArgs params) {
    auto& [id, index, red, green, blue] = params;
    auto& manager                       = host().Objects();
    manager.Primitive(id, [&](auto* obj) { obj->SetVertexColor(index, red, green, blue); });
  }

  struct ObjPrimitive_SetVertexAlphaArgs {
    using Signature = Parameters<int, int, int>;
    int id{};
    int index{};
    int alpha{};
  };

  void Func_ObjPrimitive_SetVertexAlpha(ObjPrimitive_SetVertexAlphaArgs params) {
    auto& [id, index, alpha] = params;
    auto& manager            = host().Objects();
    manager.Primitive(id, [&](auto* obj) { obj->SetVertexAlpha(index, alpha); });
  }

  struct ObjPrimitive_GetVertexPositionArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int index{};
  };

  std::vector<double> Func_ObjPrimitive_GetVertexPosition(ObjPrimitive_GetVertexPositionArgs params) {
    auto& [id, index]  = params;
    auto&      manager = host().Objects();
    math::Vec3 pos{0, 0, 0};
    manager.Primitive(id, [&](auto* obj) { pos = obj->GetVertexPosition(index); });
    std::vector<double> result{pos.x, pos.y, pos.z};
    return result;
  }

  void edit_sprite(DxScriptObjectManager& manager, int id, auto apply) {
    auto const slot = manager.Resolve(id);
    if (slot.kind() == engine::world::Kind::sprite) {
      auto sprite = manager.Row(slot);
      apply(sprite);
    } else if (
      auto* obj = dx_cast<DxScriptPrimitiveObject2D>(ports, manager.Legacy(id, slot)); obj && obj->ActorSprite()
    )
      apply(*obj->ActorSprite());
  }

  struct ObjSprite2D_SetSourceRectArgs {
    using Signature = Parameters<int, double, double, double, double>;
    int    id{};
    double left{};
    double top{};
    double right{};
    double bottom{};
  };

  void Func_ObjSprite2D_SetSourceRect(ObjSprite2D_SetSourceRectArgs params) {
    auto& [id, left, top, right, bottom] = params;
    edit_sprite(host().Objects(), id, [&](auto& sprite) {
      RECT_D rect{left, top, right, bottom};
      sprite.SetSourceRect(rect);
    });
  }

  struct ObjSprite2D_SetDestRectArgs {
    using Signature = Parameters<int, double, double, double, double>;
    int    id{};
    double left{};
    double top{};
    double right{};
    double bottom{};
  };

  void Func_ObjSprite2D_SetDestRect(ObjSprite2D_SetDestRectArgs params) {
    auto& [id, left, top, right, bottom] = params;
    edit_sprite(host().Objects(), id, [&](auto& sprite) {
      RECT_D rect{left, top, right, bottom};
      sprite.SetDestinationRect(rect);
    });
  }

  void Func_ObjSprite2D_SetDestCenter(int id) {
    edit_sprite(host().Objects(), id, [](auto& sprite) { sprite.SetDestinationCenter(); });
  }

  struct ObjSpriteList2D_SetSourceRectArgs {
    using Signature = Parameters<int, double, double, double, double>;
    int    id{};
    double left{};
    double top{};
    double right{};
    double bottom{};
  };

  void Func_ObjSpriteList2D_SetSourceRect(ObjSpriteList2D_SetSourceRectArgs params) {
    auto& [id, left, top, right, bottom] = params;
    auto* obj                            = dx_cast<DxScriptSpriteListObject2D>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;

    RECT_D rcDest = {
      static_cast<double>(left), static_cast<double>(top), static_cast<double>(right), static_cast<double>(bottom)
    };
    obj->GetSpritePointer()->SetSourceRect(rcDest);
  }

  struct ObjSpriteList2D_SetDestRectArgs {
    using Signature = Parameters<int, double, double, double, double>;
    int    id{};
    double left{};
    double top{};
    double right{};
    double bottom{};
  };

  void Func_ObjSpriteList2D_SetDestRect(ObjSpriteList2D_SetDestRectArgs params) {
    auto& [id, left, top, right, bottom] = params;
    auto* obj                            = dx_cast<DxScriptSpriteListObject2D>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;

    RECT_D rcDest = {
      static_cast<double>(left), static_cast<double>(top), static_cast<double>(right), static_cast<double>(bottom)
    };
    obj->GetSpritePointer()->SetDestinationRect(rcDest);
  }

  void Func_ObjSpriteList2D_SetDestCenter(int id) {
    auto* obj = dx_cast<DxScriptSpriteListObject2D>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;

    obj->GetSpritePointer()->SetDestinationCenter();
  }

  void Func_ObjSpriteList2D_AddVertex(int id) {
    auto* obj = dx_cast<DxScriptSpriteListObject2D>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;

    obj->AddVertex();
  }

  void Func_ObjSpriteList2D_CloseVertex(int id) {
    auto* obj = dx_cast<DxScriptSpriteListObject2D>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;

    obj->CloseVertex();
  }

  void Func_ObjSpriteList2D_ClearVertexCount(int id) {
    auto* obj = dx_cast<DxScriptSpriteListObject2D>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;

    obj->GetSpritePointer()->ClearVertexCount();
  }

  struct ObjSprite3D_SetSourceRectArgs {
    using Signature = Parameters<int, double, double, double, double>;
    int    id{};
    double left{};
    double top{};
    double right{};
    double bottom{};
  };

  void Func_ObjSprite3D_SetSourceRect(ObjSprite3D_SetSourceRectArgs params) {
    auto& [id, left, top, right, bottom] = params;
    auto* obj                            = dx_cast<DxScriptSpriteObject3D>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;

    RECT_D rcSrc = {
      static_cast<double>(left), static_cast<double>(top), static_cast<double>(right), static_cast<double>(bottom)
    };
    obj->GetSpritePointer()->SetSourceRect(rcSrc);
  }

  struct ObjSprite3D_SetDestRectArgs {
    using Signature = Parameters<int, double, double, double, double>;
    int    id{};
    double left{};
    double top{};
    double right{};
    double bottom{};
  };

  void Func_ObjSprite3D_SetDestRect(ObjSprite3D_SetDestRectArgs params) {
    auto& [id, left, top, right, bottom] = params;
    auto* obj                            = dx_cast<DxScriptSpriteObject3D>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;

    RECT_D rcDest = {
      static_cast<double>(left), static_cast<double>(top), static_cast<double>(right), static_cast<double>(bottom)
    };
    obj->GetSpritePointer()->SetDestinationRect(rcDest);
  }

  struct ObjSprite3D_SetSourceDestRectArgs {
    using Signature = Parameters<int, double, double, double, double>;
    int    id{};
    double left{};
    double top{};
    double right{};
    double bottom{};
  };

  void Func_ObjSprite3D_SetSourceDestRect(ObjSprite3D_SetSourceDestRectArgs params) {
    auto& [id, left, top, right, bottom] = params;
    auto* obj                            = dx_cast<DxScriptSpriteObject3D>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;

    RECT_D rcSrc = {
      static_cast<double>(left), static_cast<double>(top), static_cast<double>(right), static_cast<double>(bottom)
    };
    obj->GetSpritePointer()->SetSourceDestRect(rcSrc);
  }

  void Func_ObjSprite3D_SetBillboard(int id, bool bEnable) {
    auto* obj = dx_cast<DxScriptSpriteObject3D>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;

    obj->GetSpritePointer()->SetBillboardEnable(bEnable);
  }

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

  void Func_ObjTrajectory3D_SetInitialPoint(ObjTrajectory3D_SetInitialPointArgs params) {
    auto& [id, x1, y1, z1, x2, y2, z2] = params;
    auto* obj                          = dx_cast<DxScriptTrajectoryObject3D>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;

    math::Vec3 pos1(number<float>(x1), number<float>(y1), number<float>(z1));
    math::Vec3 pos2(number<float>(x2), number<float>(y2), number<float>(z2));
    obj->GetObjectPointer()->SetInitialLine(pos1, pos2);
  }

  struct ObjTrajectory3D_SetAlphaVariationArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double variation{};
  };

  void Func_ObjTrajectory3D_SetAlphaVariation(ObjTrajectory3D_SetAlphaVariationArgs params) {
    auto& [id, variation] = params;
    auto* obj             = dx_cast<DxScriptTrajectoryObject3D>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;

    obj->GetObjectPointer()->SetAlphaVariation(number<int>(variation));
  }

  struct ObjTrajectory3D_SetComplementCountArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double count{};
  };

  void Func_ObjTrajectory3D_SetComplementCount(ObjTrajectory3D_SetComplementCountArgs params) {
    auto& [id, count] = params;
    auto* obj         = dx_cast<DxScriptTrajectoryObject3D>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;

    obj->GetObjectPointer()->SetComplementCount(number<int>(count));
  }

  int Func_ObjMesh_Create() {
    typename Ports::template Entry<DxScriptMeshObject> obj = dx_create<DxScriptMeshObject>(ports);
    int                                                id  = ID_INVALID;
    if (obj != nullptr) {
      obj->requiresTick_ = false;
      id                 = host().AddObject(obj);
    }
    return id;
  }

  ScriptValue Func_ObjMesh_Load(VirtualMachine& vm, int id, std::wstring path) {
    if (path.empty()) return ScriptValue(vm.get_engine()->get_boolean_type(), false);
    auto* obj = dx_cast<DxScriptMeshObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return ScriptValue();

    typename Ports::MeshRef mesh;
    path             = PathProperty::GetUnique(path);
    std::wstring ext = PathProperty::GetFileExtension(path);

    bool res = false;
    if (ext == L".mqo") {
      mesh = dx_mesh(ports, false);
      res  = mesh->CreateFromFile(path);
    } else if (ext == L".elem") {
      mesh = dx_mesh(ports, true);
      res  = mesh->CreateFromFile(path);
    }
    if (res) { obj->mesh_ = mesh; }
    return ScriptValue(vm.get_engine()->get_boolean_type(), res);
  }

  struct ObjMesh_SetColorArgs {
    using Signature = Parameters<int, double, double, double>;
    int    id{};
    double red{};
    double green{};
    double blue{};
  };

  void Func_ObjMesh_SetColor(ObjMesh_SetColorArgs params) {
    auto& [id, red, green, blue] = params;
    auto* obj                    = dx_cast<DxScriptMeshObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;
    obj->SetColor(number<int>(red), number<int>(green), number<int>(blue));
  }

  struct ObjMesh_SetAlphaArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double alpha{};
  };

  void Func_ObjMesh_SetAlpha(ObjMesh_SetAlphaArgs params) {
    auto& [id, alpha] = params;
    auto* obj         = dx_cast<DxScriptMeshObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;
    obj->SetAlpha(number<int>(alpha));
  }

  void Func_ObjMesh_SetAnimation(int id, std::wstring anime, double frame) {
    auto* obj = dx_cast<DxScriptMeshObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;

    obj->anime_ = anime;
    obj->time_  = number<int>(frame);
  }

  void Func_ObjMesh_SetCoordinate2D(int id, bool bEnable) {
    auto* obj = dx_cast<DxScriptMeshObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;

    obj->bCoordinate2D_ = bEnable;
  }

  std::wstring Func_ObjMesh_GetPath(int id) {
    std::wstring res;

    auto* obj = dx_cast<DxScriptMeshObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return res;
    DxMesh* mesh = dx_pointer(ports, obj->mesh_);
    if (mesh == nullptr) return res;
    if (mesh->asset) res = mesh->path_;
    return res;
  }

  int Func_ObjText_Create() {
    typename Ports::template Entry<DxScriptTextObject> obj = dx_create<DxScriptTextObject>(ports);
    int                                                id  = ID_INVALID;
    if (obj != nullptr) {
      obj->requiresTick_ = false;
      id                 = host().AddObject(obj);
    }
    return id;
  }

  void Func_ObjText_SetText(int id, std::wstring wstr) {
    auto* obj = dx_cast<DxScriptTextObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;
    obj->SetText(wstr);
  }

  void Func_ObjText_SetFontType(int id, std::wstring wstr) {
    auto* obj = dx_cast<DxScriptTextObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;
    obj->SetFontType(wstr);
  }

  struct ObjText_SetFontSizeArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int size{};
  };

  void Func_ObjText_SetFontSize(ObjText_SetFontSizeArgs params) {
    auto& [id, size] = params;
    auto* obj        = dx_cast<DxScriptTextObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;
    obj->SetFontSize(size);
  }

  void Func_ObjText_SetFontBold(int id, bool bBold) {
    auto* obj = dx_cast<DxScriptTextObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;
    obj->SetFontBold(bBold);
  }

  struct ObjText_SetFontColorTopArgs {
    using Signature = Parameters<int, int, int, int>;
    int id{};
    int r{};
    int g{};
    int b{};
  };

  void Func_ObjText_SetFontColorTop(ObjText_SetFontColorTopArgs params) {
    auto& [id, r, g, b] = params;
    auto* obj           = dx_cast<DxScriptTextObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;
    obj->SetFontColorTop(r, g, b);
  }

  struct ObjText_SetFontColorBottomArgs {
    using Signature = Parameters<int, int, int, int>;
    int id{};
    int r{};
    int g{};
    int b{};
  };

  void Func_ObjText_SetFontColorBottom(ObjText_SetFontColorBottomArgs params) {
    auto& [id, r, g, b] = params;
    auto* obj           = dx_cast<DxScriptTextObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;
    obj->SetFontColorBottom(r, g, b);
  }

  struct ObjText_SetFontBorderWidthArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int width{};
  };

  void Func_ObjText_SetFontBorderWidth(ObjText_SetFontBorderWidthArgs params) {
    auto& [id, width] = params;
    auto* obj         = dx_cast<DxScriptTextObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;
    obj->SetFontBorderWidth(width);
  }

  struct ObjText_SetFontBorderTypeArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int type{};
  };

  void Func_ObjText_SetFontBorderType(ObjText_SetFontBorderTypeArgs params) {
    auto& [id, type] = params;
    auto* obj        = dx_cast<DxScriptTextObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;
    obj->SetFontBorderType(type);
  }

  struct ObjText_SetFontBorderColorArgs {
    using Signature = Parameters<int, int, int, int>;
    int id{};
    int r{};
    int g{};
    int b{};
  };

  void Func_ObjText_SetFontBorderColor(ObjText_SetFontBorderColorArgs params) {
    auto& [id, r, g, b] = params;
    auto* obj           = dx_cast<DxScriptTextObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;
    obj->SetFontBorderColor(r, g, b);
  }

  struct ObjText_SetMaxWidthArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int width{};
  };

  void Func_ObjText_SetMaxWidth(ObjText_SetMaxWidthArgs params) {
    auto& [id, width] = params;
    auto* obj         = dx_cast<DxScriptTextObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;
    obj->SetMaxWidth(width);
  }

  struct ObjText_SetMaxHeightArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int height{};
  };

  void Func_ObjText_SetMaxHeight(ObjText_SetMaxHeightArgs params) {
    auto& [id, height] = params;
    auto* obj          = dx_cast<DxScriptTextObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;
    obj->SetMaxHeight(height);
  }

  struct ObjText_SetLinePitchArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int pitch{};
  };

  void Func_ObjText_SetLinePitch(ObjText_SetLinePitchArgs params) {
    auto& [id, pitch] = params;
    auto* obj         = dx_cast<DxScriptTextObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;
    obj->SetLinePitch(pitch);
  }

  struct ObjText_SetSidePitchArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int pitch{};
  };

  void Func_ObjText_SetSidePitch(ObjText_SetSidePitchArgs params) {
    auto& [id, pitch] = params;
    auto* obj         = dx_cast<DxScriptTextObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;
    obj->SetSidePitch(pitch);
  }

  struct ObjText_SetVertexColorArgs {
    using Signature = Parameters<int, int, int, int, int>;
    int id{};
    int a{};
    int r{};
    int g{};
    int b{};
  };

  void Func_ObjText_SetVertexColor(ObjText_SetVertexColorArgs params) {
    auto& [id, a, r, g, b] = params;
    auto* obj              = dx_cast<DxScriptTextObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;
    obj->SetVertexColor(argb(a, r, g, b));
  }

  struct ObjText_SetTransCenterArgs {
    using Signature = Parameters<int, double, double>;
    int    id{};
    double centerX{};
    double centerY{};
  };

  void Func_ObjText_SetTransCenter(ObjText_SetTransCenterArgs params) {
    auto& [id, centerX, centerY] = params;
    auto* obj                    = dx_cast<DxScriptTextObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;

    obj->center_ = math::Vec2(number<float>(centerX), number<float>(centerY));
  }

  void Func_ObjText_SetAutoTransCenter(int id, bool bAutoCenter) {
    auto* obj = dx_cast<DxScriptTextObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;

    obj->bAutoCenter_ = bAutoCenter;
  }

  struct ObjText_SetHorizontalAlignmentArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int align{};
  };

  void Func_ObjText_SetHorizontalAlignment(ObjText_SetHorizontalAlignmentArgs params) {
    auto& [id, align] = params;
    auto* obj         = dx_cast<DxScriptTextObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;

    obj->SetHorizontalAlignment(align);
  }

  void Func_ObjText_SetSyntacticAnalysis(int id, bool bEnable) {
    auto* obj = dx_cast<DxScriptTextObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;

    obj->SetSyntacticAnalysis(bEnable);
  }

  ScriptValue Func_ObjText_GetTextLength(VirtualMachine& vm, int id) {
    auto* obj = dx_cast<DxScriptTextObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return ScriptValue();
    std::wstring text = obj->GetText();
    int          res  = dx_text_width(ports, text);
    return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(res));
  }

  ScriptValue Func_ObjText_GetTextLengthCU(VirtualMachine& vm, int id) {
    auto* obj = dx_cast<DxScriptTextObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return ScriptValue();
    std::vector<int> listCount = obj->GetTextCountCU();
    std::int64_t     res{};
    for (std::size_t iLine = 0; iLine < listCount.size(); iLine++) {
      int count = listCount[iLine];
      res      += count;
    }
    return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(res));
  }

  ScriptValue Func_ObjText_GetTextLengthCUL(int id) {
    auto* obj = dx_cast<DxScriptTextObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return ScriptValue();
    std::vector<int>    listCount = obj->GetTextCountCU();
    std::vector<double> listCountD;
    for (std::size_t iLine = 0; iLine < listCount.size(); iLine++) {
      int count = listCount[iLine];
      listCountD.push_back(count);
    }

    ScriptValue res = host().CreateRealArrayValue(listCountD);
    return res;
  }

  ScriptValue Func_ObjText_GetTotalWidth(VirtualMachine& vm, int id) {
    auto* obj = dx_cast<DxScriptTextObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return ScriptValue();

    int res = obj->GetTotalWidth();
    return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(res));
  }

  ScriptValue Func_ObjText_GetTotalHeight(VirtualMachine& vm, int id) {
    auto* obj = dx_cast<DxScriptTextObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return ScriptValue();

    int res = obj->GetTotalHeight();
    return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(res));
  }

  int Func_ObjSound_Create() { return host().AddObject(dx_create<DxSoundObject>(ports)); }

  ScriptValue Func_ObjSound_Load(VirtualMachine& vm, int id, std::wstring path) {
    auto* obj = dx_cast<DxSoundObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return ScriptValue();

    bool bLoad = obj->Load(path);

    return ScriptValue(vm.get_engine()->get_boolean_type(), bLoad);
  }

  void Func_ObjSound_Play(int id) {
    auto* obj = dx_cast<DxSoundObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;
    runtime::Player player = obj->GetPlayer();
    if (player == nullptr) return;

    host().Objects().ReserveSound(player, obj->GetStyle());
  }

  void Func_ObjSound_Stop(int id) {
    auto* obj = dx_cast<DxSoundObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;
    runtime::Player player = obj->GetPlayer();
    if (player == nullptr) return;

    host().Objects().DeleteReservedSound(player);
    if (!player->Stop()) ++sound_failures_;
  }

  struct ObjSound_SetVolumeRateArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double rate{};
  };

  void Func_ObjSound_SetVolumeRate(ObjSound_SetVolumeRateArgs params) {
    auto& [id, rate] = params;
    auto* obj        = dx_cast<DxSoundObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;
    runtime::Player player = obj->GetPlayer();
    if (player == nullptr) return;

    if (!player->SetVolumeRate(rate)) ++sound_failures_;
  }

  struct ObjSound_SetPanRateArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double rate{};
  };

  void Func_ObjSound_SetPanRate(ObjSound_SetPanRateArgs params) {
    auto& [id, rate] = params;
    auto* obj        = dx_cast<DxSoundObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;
    runtime::Player player = obj->GetPlayer();
    if (player == nullptr) return;

    if (!player->SetPanRate(rate)) ++sound_failures_;
  }

  struct ObjSound_SetFadeArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double fade{};
  };

  void Func_ObjSound_SetFade(ObjSound_SetFadeArgs params) {
    auto& [id, fade] = params;
    auto* obj        = dx_cast<DxSoundObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;
    runtime::Player player = obj->GetPlayer();
    if (player == nullptr) return;

    if (!player->SetFade(fade)) ++sound_failures_;
  }

  void Func_ObjSound_SetLoopEnable(int id, bool bLoop) {
    auto* obj = dx_cast<DxSoundObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;
    runtime::Player player = obj->GetPlayer();
    if (player == nullptr) return;

    SoundPlayer::PlayStyle& style = obj->GetStyle();
    style.SetLoopEnable(bLoop);
  }

  struct ObjSound_SetLoopTimeArgs {
    using Signature = Parameters<int, double, double>;
    int    id{};
    double startTime{};
    double endTime{};
  };

  void Func_ObjSound_SetLoopTime(ObjSound_SetLoopTimeArgs params) {
    auto& [id, startTime, endTime] = params;
    auto* obj                      = dx_cast<DxSoundObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;
    runtime::Player player = obj->GetPlayer();
    if (player == nullptr) return;

    SoundPlayer::PlayStyle& style = obj->GetStyle();
    style.SetLoopStartTime(startTime);
    style.SetLoopEndTime(endTime);
  }

  struct ObjSound_SetLoopSampleCountArgs {
    using Signature = Parameters<int, double, double>;
    int    id{};
    double startSample{};
    double endSample{};
  };

  void Func_ObjSound_SetLoopSampleCount(ObjSound_SetLoopSampleCountArgs params) {
    auto& [id, startSample, endSample] = params;
    auto* obj                          = dx_cast<DxSoundObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;
    runtime::Player player = obj->GetPlayer();
    if (player == nullptr) return;

    auto rate = player->sample_rate();
    if (!rate) return;
    double                  startTime = startSample / static_cast<double>(rate);
    double                  endTime   = endSample / static_cast<double>(rate);
    SoundPlayer::PlayStyle& style     = obj->GetStyle();
    style.SetLoopStartTime(startTime);
    style.SetLoopEndTime(endTime);
  }

  void Func_ObjSound_SetRestartEnable(int id, bool bRestart) {
    auto* obj = dx_cast<DxSoundObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;
    runtime::Player player = obj->GetPlayer();
    if (player == nullptr) return;

    SoundPlayer::PlayStyle& style = obj->GetStyle();
    style.SetRestart(bRestart);
  }

  struct ObjSound_SetSoundDivisionArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int div{};
  };

  void Func_ObjSound_SetSoundDivision(ObjSound_SetSoundDivisionArgs params) {
    auto& [id, div] = params;
    auto* obj       = dx_cast<DxSoundObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;
    runtime::Player player = obj->GetPlayer();
    if (player == nullptr) return;

    if (!player->SetSoundDivision(div)) ++sound_failures_;
  }

  ScriptValue Func_ObjSound_IsPlaying(VirtualMachine& vm, int id) {
    auto* obj = dx_cast<DxSoundObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return ScriptValue();
    runtime::Player player = obj->GetPlayer();
    if (player == nullptr) return ScriptValue(vm.get_engine()->get_boolean_type(), false);

    bool bPlay = player->IsPlaying();

    return ScriptValue(vm.get_engine()->get_boolean_type(), bPlay);
  }

  ScriptValue Func_ObjSound_GetVolumeRate(VirtualMachine& vm, int id) {
    auto* obj = dx_cast<DxSoundObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return ScriptValue();
    runtime::Player player = obj->GetPlayer();
    if (player == nullptr) return ScriptValue(vm.get_engine()->get_real_type(), 0.0);

    double rate = player->GetVolumeRate();

    return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(rate));
  }

  int Func_ObjFile_Create(int type) {
    typename Ports::template Entry<DxFileObject> obj;
    if (type == OBJ_FILE_TEXT) {
      obj = dx_create<DxTextFileObject>(ports);
    } else if (type == OBJ_FILE_BINARY) {
      obj = dx_create<DxBinaryFileObject>(ports);
    }

    int id = ID_INVALID;
    if (obj != nullptr) {
      obj->Initialize();
      obj->manager_ = std::addressof(host().Objects());
      id            = host().AddObject(obj);
    }
    return id;
  }

  bool Func_ObjFile_Open(int id, std::wstring path) {
    if (path.empty()) return false;
    auto* obj = dx_cast<DxFileObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return false;

    return obj->OpenR(PathProperty::GetUnique(std::move(path)));
  }

  bool Func_ObjFile_OpenNW(int id, std::wstring path) {
    if (path.empty()) return false;
    auto* obj = dx_cast<DxFileObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return false;

    return obj->OpenW(PathProperty::GetUnique(std::move(path)));
  }

  ScriptValue Func_ObjFile_Store(VirtualMachine& vm, int id) {
    auto* obj = dx_cast<DxFileObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return ScriptValue(vm.get_engine()->get_boolean_type(), false);

    bool res = obj->Store();
    return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(res));
  }

  double Func_ObjFile_GetSize(int id) {
    auto* obj = dx_cast<DxFileObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return 0.0;

    return static_cast<double>(obj->size());
  }

  double Func_ObjFileT_GetLineCount(int id) {
    auto* obj = dx_cast<DxTextFileObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return 0.0;

    int res = obj->GetLineCount();
    return static_cast<double>(res);
  }

  struct ObjFileT_GetLineTextArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int pos{};
  };

  std::wstring Func_ObjFileT_GetLineText(ObjFileT_GetLineTextArgs params) {
    auto& [id, pos] = params;
    auto* obj       = dx_cast<DxTextFileObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return std::wstring();

    std::string  line = obj->GetLine(pos);
    std::wstring res  = to_wide(line);
    return res;
  }

  struct ObjFileT_SplitLineTextArgs {
    using Signature = Parameters<VirtualMachine&, int, int, std::wstring>;
    VirtualMachine& vm;
    int             id{};
    int             pos{};
    std::wstring    delimiter{};
  };

  ScriptValue Func_ObjFileT_SplitLineText(ObjFileT_SplitLineTextArgs params) {
    auto& [vm, id, pos, delimiter] = params;
    auto* obj                      = dx_cast<DxTextFileObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return ScriptValue(vm.get_engine()->get_string_type(), std::wstring());

    std::string              delim = to_mbcs(delimiter);
    std::string              line  = obj->GetLine(pos);
    std::vector<std::string> list  = utility::split(line, delim);

    ScriptValue res = host().CreateStringArrayValue(list);
    return res;
  }

  void Func_ObjFileT_AddLine(int id, std::wstring const& line) {
    auto* obj = dx_cast<DxTextFileObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;

    std::string str = to_mbcs(line);
    obj->AddLine(str);
  }

  void Func_ObjFileT_ClearLine(int id) {
    auto* obj = dx_cast<DxTextFileObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;

    obj->ClearLine();
  }

  struct ObjFileB_SetByteOrderArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int order{};
  };

  void Func_ObjFileB_SetByteOrder(ObjFileB_SetByteOrderArgs params) {
    auto& [id, order] = params;
    auto* obj         = dx_cast<DxBinaryFileObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;

    obj->file.set_byte_order(order == 1 ? engine::script::ByteOrder::big : engine::script::ByteOrder::little);
  }

  struct ObjFileB_SetCharacterCodeArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double encoding{};
  };

  void Func_ObjFileB_SetCharacterCode(ObjFileB_SetCharacterCodeArgs params) {
    auto& [id, encoding] = params;
    auto* obj            = dx_cast<DxBinaryFileObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;

    unsigned int code = number<unsigned>(encoding);
    obj->code         = code;
  }

  double Func_ObjFileB_GetPointer(int id) {
    auto* obj = dx_cast<DxBinaryFileObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return -1.0;

    return static_cast<double>(obj->file.position());
  }

  struct ObjFileB_SeekArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int pos{};
  };

  void Func_ObjFileB_Seek(ObjFileB_SeekArgs params) {
    auto& [id, pos] = params;
    auto* obj       = dx_cast<DxBinaryFileObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return;

    obj->file.seek(static_cast<std::size_t>(std::max(0, pos)));
  }

  ScriptValue Func_ObjFileB_ReadBoolean(VirtualMachine& vm, int id) {
    auto* obj = dx_cast<DxBinaryFileObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return ScriptValue(vm.get_engine()->get_real_type(), -1.0);
    if (!obj->IsReadableSize(1)) {
      host().RaiseError(L"End of file error");
      return {};
    }

    return ScriptValue(vm.get_engine()->get_boolean_type(), obj->file.read_bool());
  }

  double Func_ObjFileB_ReadByte(int id) {
    auto* obj = dx_cast<DxBinaryFileObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return -1.0;
    if (!obj->IsReadableSize(1)) {
      host().RaiseError(L"End of file error");
      return {};
    }

    return static_cast<double>(obj->file.read_i8());
  }

  double Func_ObjFileB_ReadShort(int id) {
    auto* obj = dx_cast<DxBinaryFileObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return 0.0;
    if (!obj->IsReadableSize(2)) {
      host().RaiseError(L"End of file error");
      return {};
    }

    return static_cast<double>(obj->file.read_i16());
  }

  double Func_ObjFileB_ReadInteger(int id) {
    auto* obj = dx_cast<DxBinaryFileObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return -1.0;
    if (!obj->IsReadableSize(4)) {
      host().RaiseError(L"End of file error");
      return {};
    }

    return static_cast<double>(obj->file.read_i32());
  }

  double Func_ObjFileB_ReadLong(int id) {
    auto* obj = dx_cast<DxBinaryFileObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return -1.0;
    if (!obj->IsReadableSize(8)) {
      host().RaiseError(L"End of file error");
      return {};
    }

    return static_cast<double>(obj->file.read_i64());
  }

  double Func_ObjFileB_ReadFloat(int id) {
    auto* obj = dx_cast<DxBinaryFileObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return -1.0;
    if (!obj->IsReadableSize(4)) {
      host().RaiseError(L"End of file error");
      return {};
    }

    return static_cast<double>(obj->file.read_f32());
  }

  double Func_ObjFileB_ReadDouble(int id) {
    auto* obj = dx_cast<DxBinaryFileObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return -1.0;
    if (!obj->IsReadableSize(8)) {
      host().RaiseError(L"End of file error");
      return {};
    }

    return static_cast<double>(obj->file.read_f64());
  }

  struct ObjFileB_ReadStringArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int readSize{};
  };

  std::wstring Func_ObjFileB_ReadString(ObjFileB_ReadStringArgs params) {
    auto& [id, readSize] = params;
    auto* obj            = dx_cast<DxBinaryFileObject>(ports, host().GetObjectPointer(id));
    if (obj == nullptr) return std::wstring();

    if (readSize < 0 || !obj->IsReadableSize(readSize)) {
      host().RaiseError(L"End of file error");
      return {};
    }

    using Page = engine::text::CodePage;

    switch (obj->code) {
    case CODE_ACP    : return obj->file.read_string(readSize, Page::shift_jis);
    case CODE_UTF8   : return to_wide(engine::text::to_codepage(obj->file.read_string(readSize, Page::utf8), 0));
    case CODE_UTF16LE:
    case CODE_UTF16BE:
      return to_wide(
        to_mbcs(obj->file.read_string(readSize, obj->code == CODE_UTF16LE ? Page::utf16_le : Page::utf16_be))
      );
    default:
      if (obj->file.read_bytes(readSize).empty()) return {};
      return {};
    }
  }

  static consteval auto functions() {
    return std::array{
      DxAdapter::bind<Host, &DxBindings::Func_InstallFont>("InstallFont", &DxBindings::Func_InstallFont),
      DxAdapter::bind<Host, &DxBindings::Func_LoadSound>("LoadSound", &DxBindings::Func_LoadSound),
      DxAdapter::bind<Host, &DxBindings::Func_RemoveSound>("RemoveSound", &DxBindings::Func_RemoveSound),
      DxAdapter::bind<Host, &DxBindings::Func_PlayBGM>("PlayBGM", &DxBindings::Func_PlayBGM),
      DxAdapter::bind<Host, &DxBindings::Func_PlaySE>("PlaySE", &DxBindings::Func_PlaySE),
      DxAdapter::bind<Host, &DxBindings::Func_StopSound>("StopSound", &DxBindings::Func_StopSound),
      DxAdapter::bind<Host, &DxBindings::Func_GetKeyState>("GetKeyState", &DxBindings::Func_GetKeyState, true),
      DxAdapter::bind<Host, &DxBindings::Func_GetMouseX>("GetMouseX", &DxBindings::Func_GetMouseX),
      DxAdapter::bind<Host, &DxBindings::Func_GetMouseY>("GetMouseY", &DxBindings::Func_GetMouseY),
      DxAdapter::bind<Host, &DxBindings::Func_GetMouseMoveZ>("GetMouseMoveZ", &DxBindings::Func_GetMouseMoveZ),
      DxAdapter::bind<Host, &DxBindings::Func_GetMouseState>("GetMouseState", &DxBindings::Func_GetMouseState),
      DxAdapter::bind<Host, &DxBindings::Func_GetVirtualKeyState>(
        "GetVirtualKeyState", &DxBindings::Func_GetVirtualKeyState, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_SetVirtualKeyState>(
        "SetVirtualKeyState", &DxBindings::Func_SetVirtualKeyState
      ),
      DxAdapter::bind<Host, &DxBindings::Func_GetScreenWidth>("GetScreenWidth", &DxBindings::Func_GetScreenWidth, true),
      DxAdapter::bind<Host, &DxBindings::Func_GetScreenHeight>(
        "GetScreenHeight", &DxBindings::Func_GetScreenHeight, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_LoadTexture>("LoadTexture", &DxBindings::Func_LoadTexture),
      DxAdapter::bind<Host, &DxBindings::Func_LoadTextureInLoadThread>(
        "LoadTextureInLoadThread", &DxBindings::Func_LoadTextureInLoadThread
      ),
      DxAdapter::bind<Host, &DxBindings::Func_RemoveTexture>("RemoveTexture", &DxBindings::Func_RemoveTexture),
      DxAdapter::bind<Host, &DxBindings::Func_GetTextureWidth>(
        "GetTextureWidth", &DxBindings::Func_GetTextureWidth, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_GetTextureHeight>(
        "GetTextureHeight", &DxBindings::Func_GetTextureHeight, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_SetFogEnable>("SetFogEnable", &DxBindings::Func_SetFogEnable),
      DxAdapter::bind<Host, &DxBindings::Func_SetFogParam>("SetFogParam", &DxBindings::Func_SetFogParam),
      DxAdapter::bind<Host, &DxBindings::Func_CreateRenderTarget>(
        "CreateRenderTarget", &DxBindings::Func_CreateRenderTarget
      ),
      DxAdapter::bind<Host, &DxBindings::Func_SetRenderTarget>("SetRenderTarget", &DxBindings::Func_SetRenderTarget),
      DxAdapter::bind<Host, &DxBindings::Func_GetTransitionRenderTargetName>(
        "GetTransitionRenderTargetName", &DxBindings::Func_GetTransitionRenderTargetName
      ),
      DxAdapter::bind<Host, &DxBindings::Func_SaveRenderedTextureA1>(
        "SaveRenderedTextureA1", &DxBindings::Func_SaveRenderedTextureA1
      ),
      DxAdapter::bind<Host, &DxBindings::Func_SaveRenderedTextureA2>(
        "SaveRenderedTextureA2", &DxBindings::Func_SaveRenderedTextureA2
      ),
      DxAdapter::bind<Host, &DxBindings::Func_IsPixelShaderSupported>(
        "IsPixelShaderSupported", &DxBindings::Func_IsPixelShaderSupported
      ),
      DxAdapter::bind<Host, &DxBindings::Func_SetShader>("SetShader", &DxBindings::Func_SetShader),
      DxAdapter::bind<Host, &DxBindings::Func_SetShaderI>("SetShaderI", &DxBindings::Func_SetShaderI),
      DxAdapter::bind<Host, &DxBindings::Func_ResetShader>("ResetShader", &DxBindings::Func_ResetShader),
      DxAdapter::bind<Host, &DxBindings::Func_ResetShaderI>("ResetShaderI", &DxBindings::Func_ResetShaderI),
      DxAdapter::bind<Host, &DxBindings::Func_SetCameraFocusX>("SetCameraFocusX", &DxBindings::Func_SetCameraFocusX),
      DxAdapter::bind<Host, &DxBindings::Func_SetCameraFocusY>("SetCameraFocusY", &DxBindings::Func_SetCameraFocusY),
      DxAdapter::bind<Host, &DxBindings::Func_SetCameraFocusZ>("SetCameraFocusZ", &DxBindings::Func_SetCameraFocusZ),
      DxAdapter::bind<Host, &DxBindings::Func_SetCameraFocusXYZ>(
        "SetCameraFocusXYZ", &DxBindings::Func_SetCameraFocusXYZ
      ),
      DxAdapter::bind<Host, &DxBindings::Func_SetCameraRadius>("SetCameraRadius", &DxBindings::Func_SetCameraRadius),
      DxAdapter::bind<Host, &DxBindings::Func_SetCameraAzimuthAngle>(
        "SetCameraAzimuthAngle", &DxBindings::Func_SetCameraAzimuthAngle
      ),
      DxAdapter::bind<Host, &DxBindings::Func_SetCameraElevationAngle>(
        "SetCameraElevationAngle", &DxBindings::Func_SetCameraElevationAngle
      ),
      DxAdapter::bind<Host, &DxBindings::Func_SetCameraYaw>("SetCameraYaw", &DxBindings::Func_SetCameraYaw),
      DxAdapter::bind<Host, &DxBindings::Func_SetCameraPitch>("SetCameraPitch", &DxBindings::Func_SetCameraPitch),
      DxAdapter::bind<Host, &DxBindings::Func_SetCameraRoll>("SetCameraRoll", &DxBindings::Func_SetCameraRoll),
      DxAdapter::bind<Host, &DxBindings::Func_GetCameraX>("GetCameraX", &DxBindings::Func_GetCameraX),
      DxAdapter::bind<Host, &DxBindings::Func_GetCameraY>("GetCameraY", &DxBindings::Func_GetCameraY),
      DxAdapter::bind<Host, &DxBindings::Func_GetCameraZ>("GetCameraZ", &DxBindings::Func_GetCameraZ),
      DxAdapter::bind<Host, &DxBindings::Func_GetCameraFocusX>("GetCameraFocusX", &DxBindings::Func_GetCameraFocusX),
      DxAdapter::bind<Host, &DxBindings::Func_GetCameraFocusY>("GetCameraFocusY", &DxBindings::Func_GetCameraFocusY),
      DxAdapter::bind<Host, &DxBindings::Func_GetCameraFocusZ>("GetCameraFocusZ", &DxBindings::Func_GetCameraFocusZ),
      DxAdapter::bind<Host, &DxBindings::Func_GetCameraRadius>("GetCameraRadius", &DxBindings::Func_GetCameraRadius),
      DxAdapter::bind<Host, &DxBindings::Func_GetCameraAzimuthAngle>(
        "GetCameraAzimuthAngle", &DxBindings::Func_GetCameraAzimuthAngle
      ),
      DxAdapter::bind<Host, &DxBindings::Func_GetCameraElevationAngle>(
        "GetCameraElevationAngle", &DxBindings::Func_GetCameraElevationAngle
      ),
      DxAdapter::bind<Host, &DxBindings::Func_GetCameraYaw>("GetCameraYaw", &DxBindings::Func_GetCameraYaw),
      DxAdapter::bind<Host, &DxBindings::Func_GetCameraPitch>("GetCameraPitch", &DxBindings::Func_GetCameraPitch),
      DxAdapter::bind<Host, &DxBindings::Func_GetCameraRoll>("GetCameraRoll", &DxBindings::Func_GetCameraRoll),
      DxAdapter::bind<Host, &DxBindings::Func_SetCameraPerspectiveClip>(
        "SetCameraPerspectiveClip", &DxBindings::Func_SetCameraPerspectiveClip
      ),
      DxAdapter::bind<Host, &DxBindings::Func_Set2DCameraFocusX>(
        "Set2DCameraFocusX", &DxBindings::Func_Set2DCameraFocusX
      ),
      DxAdapter::bind<Host, &DxBindings::Func_Set2DCameraFocusY>(
        "Set2DCameraFocusY", &DxBindings::Func_Set2DCameraFocusY
      ),
      DxAdapter::bind<Host, &DxBindings::Func_Set2DCameraAngleZ>(
        "Set2DCameraAngleZ", &DxBindings::Func_Set2DCameraAngleZ
      ),
      DxAdapter::bind<Host, &DxBindings::Func_Set2DCameraRatio>("Set2DCameraRatio", &DxBindings::Func_Set2DCameraRatio),
      DxAdapter::bind<Host, &DxBindings::Func_Set2DCameraRatioX>(
        "Set2DCameraRatioX", &DxBindings::Func_Set2DCameraRatioX
      ),
      DxAdapter::bind<Host, &DxBindings::Func_Set2DCameraRatioY>(
        "Set2DCameraRatioY", &DxBindings::Func_Set2DCameraRatioY
      ),
      DxAdapter::bind<Host, &DxBindings::Func_Reset2DCamera>("Reset2DCamera", &DxBindings::Func_Reset2DCamera),
      DxAdapter::bind<Host, &DxBindings::Func_Get2DCameraX>("Get2DCameraX", &DxBindings::Func_Get2DCameraX),
      DxAdapter::bind<Host, &DxBindings::Func_Get2DCameraY>("Get2DCameraY", &DxBindings::Func_Get2DCameraY),
      DxAdapter::bind<Host, &DxBindings::Func_Get2DCameraAngleZ>(
        "Get2DCameraAngleZ", &DxBindings::Func_Get2DCameraAngleZ
      ),
      DxAdapter::bind<Host, &DxBindings::Func_Get2DCameraRatio>("Get2DCameraRatio", &DxBindings::Func_Get2DCameraRatio),
      DxAdapter::bind<Host, &DxBindings::Func_Get2DCameraRatioX>(
        "Get2DCameraRatioX", &DxBindings::Func_Get2DCameraRatioX
      ),
      DxAdapter::bind<Host, &DxBindings::Func_Get2DCameraRatioY>(
        "Get2DCameraRatioY", &DxBindings::Func_Get2DCameraRatioY
      ),
      DxAdapter::bind<Host, &DxBindings::Func_GetObjectDistance>(
        "GetObjectDistance", &DxBindings::Func_GetObjectDistance, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_GetObject2dPosition>(
        "GetObject2dPosition", &DxBindings::Func_GetObject2dPosition
      ),
      DxAdapter::bind<Host, &DxBindings::Func_Get2dPosition>("Get2dPosition", &DxBindings::Func_Get2dPosition),
      DxAdapter::bind<Host, &DxBindings::Func_Obj_Delete>("Obj_Delete", &DxBindings::Func_Obj_Delete, true),
      DxAdapter::bind<Host, &DxBindings::Func_Obj_IsDeleted>(
        "Obj_IsDeleted", &DxBindings::Func_Obj_IsDeleted, true, NumericBinding::deleted
      ),
      DxAdapter::bind<Host, &DxBindings::Func_Obj_SetVisible>("Obj_SetVisible", &DxBindings::Func_Obj_SetVisible, true),
      DxAdapter::bind<Host, &DxBindings::Func_Obj_IsVisible>("Obj_IsVisible", &DxBindings::Func_Obj_IsVisible, true),
      DxAdapter::bind<Host, &DxBindings::Func_Obj_SetRenderPriority>(
        "Obj_SetRenderPriority", &DxBindings::Func_Obj_SetRenderPriority, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_Obj_SetRenderPriorityI>(
        "Obj_SetRenderPriorityI", &DxBindings::Func_Obj_SetRenderPriorityI, true, NumericBinding::priority
      ),
      DxAdapter::bind<Host, &DxBindings::Func_Obj_GetRenderPriority>(
        "Obj_GetRenderPriority", &DxBindings::Func_Obj_GetRenderPriority, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_Obj_GetRenderPriorityI>(
        "Obj_GetRenderPriorityI", &DxBindings::Func_Obj_GetRenderPriorityI, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_Obj_GetValue>("Obj_GetValue", &DxBindings::Func_Obj_GetValue, true),
      DxAdapter::bind<Host, &DxBindings::Func_Obj_GetValueD>("Obj_GetValueD", &DxBindings::Func_Obj_GetValueD, true),
      DxAdapter::bind<Host, &DxBindings::Func_Obj_SetValue>("Obj_SetValue", &DxBindings::Func_Obj_SetValue, true),
      DxAdapter::bind<Host, &DxBindings::Func_Obj_DeleteValue>(
        "Obj_DeleteValue", &DxBindings::Func_Obj_DeleteValue, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_Obj_IsValueExists>(
        "Obj_IsValueExists", &DxBindings::Func_Obj_IsValueExists, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_Obj_GetType>("Obj_GetType", &DxBindings::Func_Obj_GetType, true),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_SetX>(
        "ObjRender_SetX", &DxBindings::Func_ObjRender_SetX, true, NumericBinding::render_x_set
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_SetY>(
        "ObjRender_SetY", &DxBindings::Func_ObjRender_SetY, true, NumericBinding::render_y_set
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_SetZ>("ObjRender_SetZ", &DxBindings::Func_ObjRender_SetZ, true),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_SetPosition>(
        "ObjRender_SetPosition", &DxBindings::Func_ObjRender_SetPosition, true, NumericBinding::position
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_SetAngleX>(
        "ObjRender_SetAngleX", &DxBindings::Func_ObjRender_SetAngleX, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_SetAngleY>(
        "ObjRender_SetAngleY", &DxBindings::Func_ObjRender_SetAngleY, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_SetAngleZ>(
        "ObjRender_SetAngleZ", &DxBindings::Func_ObjRender_SetAngleZ, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_SetAngleXYZ>(
        "ObjRender_SetAngleXYZ", &DxBindings::Func_ObjRender_SetAngleXYZ, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_SetScaleX>(
        "ObjRender_SetScaleX", &DxBindings::Func_ObjRender_SetScaleX, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_SetScaleY>(
        "ObjRender_SetScaleY", &DxBindings::Func_ObjRender_SetScaleY, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_SetScaleZ>(
        "ObjRender_SetScaleZ", &DxBindings::Func_ObjRender_SetScaleZ, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_SetScaleXYZ>(
        "ObjRender_SetScaleXYZ", &DxBindings::Func_ObjRender_SetScaleXYZ, true, NumericBinding::scale
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_SetColor>(
        "ObjRender_SetColor", &DxBindings::Func_ObjRender_SetColor, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_SetColorHSV>(
        "ObjRender_SetColorHSV", &DxBindings::Func_ObjRender_SetColorHSV, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_SetAlpha>(
        "ObjRender_SetAlpha", &DxBindings::Func_ObjRender_SetAlpha, true, NumericBinding::alpha
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_SetBlendType>(
        "ObjRender_SetBlendType", &DxBindings::Func_ObjRender_SetBlendType, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_GetX>("ObjRender_GetX", &DxBindings::Func_ObjRender_GetX, true),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_GetY>("ObjRender_GetY", &DxBindings::Func_ObjRender_GetY, true),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_GetZ>(
        "ObjRender_GetZ", &DxBindings::Func_ObjRender_GetZ, true, NumericBinding::render_z
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_GetAngleX>(
        "ObjRender_GetAngleX", &DxBindings::Func_ObjRender_GetAngleX, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_GetAngleY>(
        "ObjRender_GetAngleY", &DxBindings::Func_ObjRender_GetAngleY, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_GetAngleZ>(
        "ObjRender_GetAngleZ", &DxBindings::Func_ObjRender_GetAngleZ, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_GetScaleX>(
        "ObjRender_GetScaleX", &DxBindings::Func_ObjRender_GetScaleX, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_GetScaleY>(
        "ObjRender_GetScaleY", &DxBindings::Func_ObjRender_GetScaleY, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_GetScaleZ>(
        "ObjRender_GetScaleZ", &DxBindings::Func_ObjRender_GetScaleZ, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_SetZWrite>(
        "ObjRender_SetZWrite", &DxBindings::Func_ObjRender_SetZWrite, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_SetZTest>(
        "ObjRender_SetZTest", &DxBindings::Func_ObjRender_SetZTest, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_SetFogEnable>(
        "ObjRender_SetFogEnable", &DxBindings::Func_ObjRender_SetFogEnable, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_SetCullingMode>(
        "ObjRender_SetCullingMode", &DxBindings::Func_ObjRender_SetCullingMode, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_SetRalativeObject>(
        "ObjRender_SetRalativeObject", &DxBindings::Func_ObjRender_SetRalativeObject, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_SetPermitCamera>(
        "ObjRender_SetPermitCamera", &DxBindings::Func_ObjRender_SetPermitCamera, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjRender_GetBlendType>(
        "ObjRender_GetBlendType", &DxBindings::Func_ObjRender_GetBlendType, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjShader_Create>("ObjShader_Create", &DxBindings::Func_ObjShader_Create),
      DxAdapter::bind<Host, &DxBindings::Func_ObjShader_SetShaderF>(
        "ObjShader_SetShaderF", &DxBindings::Func_ObjShader_SetShaderF
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjShader_SetShaderO>(
        "ObjShader_SetShaderO", &DxBindings::Func_ObjShader_SetShaderO
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjShader_ResetShader>(
        "ObjShader_ResetShader", &DxBindings::Func_ObjShader_ResetShader
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjShader_SetTechnique>(
        "ObjShader_SetTechnique", &DxBindings::Func_ObjShader_SetTechnique
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjShader_SetMatrix>(
        "ObjShader_SetMatrix", &DxBindings::Func_ObjShader_SetMatrix
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjShader_SetMatrixArray>(
        "ObjShader_SetMatrixArray", &DxBindings::Func_ObjShader_SetMatrixArray
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjShader_SetVector>(
        "ObjShader_SetVector", &DxBindings::Func_ObjShader_SetVector, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjShader_SetFloat>(
        "ObjShader_SetFloat", &DxBindings::Func_ObjShader_SetFloat, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjShader_SetFloatArray>(
        "ObjShader_SetFloatArray", &DxBindings::Func_ObjShader_SetFloatArray
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjShader_SetTexture>(
        "ObjShader_SetTexture", &DxBindings::Func_ObjShader_SetTexture
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjPrimitive_Create>(
        "ObjPrim_Create", &DxBindings::Func_ObjPrimitive_Create, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjPrimitive_SetPrimitiveType>(
        "ObjPrim_SetPrimitiveType", &DxBindings::Func_ObjPrimitive_SetPrimitiveType, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjPrimitive_SetVertexCount>(
        "ObjPrim_SetVertexCount", &DxBindings::Func_ObjPrimitive_SetVertexCount, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjPrimitive_SetTexture>(
        "ObjPrim_SetTexture", &DxBindings::Func_ObjPrimitive_SetTexture, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjPrimitive_GetVertexCount>(
        "ObjPrim_GetVertexCount", &DxBindings::Func_ObjPrimitive_GetVertexCount, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjPrimitive_SetVertexPosition>(
        "ObjPrim_SetVertexPosition", &DxBindings::Func_ObjPrimitive_SetVertexPosition, true, NumericBinding::vertex
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjPrimitive_SetVertexUV>(
        "ObjPrim_SetVertexUV", &DxBindings::Func_ObjPrimitive_SetVertexUV, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjPrimitive_SetVertexUVT>(
        "ObjPrim_SetVertexUVT", &DxBindings::Func_ObjPrimitive_SetVertexUVT, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjPrimitive_SetVertexColor>(
        "ObjPrim_SetVertexColor", &DxBindings::Func_ObjPrimitive_SetVertexColor, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjPrimitive_SetVertexAlpha>(
        "ObjPrim_SetVertexAlpha", &DxBindings::Func_ObjPrimitive_SetVertexAlpha, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjPrimitive_GetVertexPosition>(
        "ObjPrim_GetVertexPosition", &DxBindings::Func_ObjPrimitive_GetVertexPosition, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjSprite2D_SetSourceRect>(
        "ObjSprite2D_SetSourceRect", &DxBindings::Func_ObjSprite2D_SetSourceRect, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjSprite2D_SetDestRect>(
        "ObjSprite2D_SetDestRect", &DxBindings::Func_ObjSprite2D_SetDestRect, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjSprite2D_SetDestCenter>(
        "ObjSprite2D_SetDestCenter", &DxBindings::Func_ObjSprite2D_SetDestCenter, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjSpriteList2D_SetSourceRect>(
        "ObjSpriteList2D_SetSourceRect", &DxBindings::Func_ObjSpriteList2D_SetSourceRect, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjSpriteList2D_SetDestRect>(
        "ObjSpriteList2D_SetDestRect", &DxBindings::Func_ObjSpriteList2D_SetDestRect, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjSpriteList2D_SetDestCenter>(
        "ObjSpriteList2D_SetDestCenter", &DxBindings::Func_ObjSpriteList2D_SetDestCenter, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjSpriteList2D_AddVertex>(
        "ObjSpriteList2D_AddVertex", &DxBindings::Func_ObjSpriteList2D_AddVertex, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjSpriteList2D_CloseVertex>(
        "ObjSpriteList2D_CloseVertex", &DxBindings::Func_ObjSpriteList2D_CloseVertex, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjSpriteList2D_ClearVertexCount>(
        "ObjSpriteList2D_ClearVertexCount", &DxBindings::Func_ObjSpriteList2D_ClearVertexCount, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjSprite3D_SetSourceRect>(
        "ObjSprite3D_SetSourceRect", &DxBindings::Func_ObjSprite3D_SetSourceRect, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjSprite3D_SetDestRect>(
        "ObjSprite3D_SetDestRect", &DxBindings::Func_ObjSprite3D_SetDestRect, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjSprite3D_SetSourceDestRect>(
        "ObjSprite3D_SetSourceDestRect", &DxBindings::Func_ObjSprite3D_SetSourceDestRect, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjSprite3D_SetBillboard>(
        "ObjSprite3D_SetBillboard", &DxBindings::Func_ObjSprite3D_SetBillboard, true
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjTrajectory3D_SetInitialPoint>(
        "ObjTrajectory3D_SetInitialPoint", &DxBindings::Func_ObjTrajectory3D_SetInitialPoint
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjTrajectory3D_SetAlphaVariation>(
        "ObjTrajectory3D_SetAlphaVariation", &DxBindings::Func_ObjTrajectory3D_SetAlphaVariation
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjTrajectory3D_SetComplementCount>(
        "ObjTrajectory3D_SetComplementCount", &DxBindings::Func_ObjTrajectory3D_SetComplementCount
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjMesh_Create>("ObjMesh_Create", &DxBindings::Func_ObjMesh_Create),
      DxAdapter::bind<Host, &DxBindings::Func_ObjMesh_Load>("ObjMesh_Load", &DxBindings::Func_ObjMesh_Load),
      DxAdapter::bind<Host, &DxBindings::Func_ObjMesh_SetColor>("ObjMesh_SetColor", &DxBindings::Func_ObjMesh_SetColor),
      DxAdapter::bind<Host, &DxBindings::Func_ObjMesh_SetAlpha>("ObjMesh_SetAlpha", &DxBindings::Func_ObjMesh_SetAlpha),
      DxAdapter::bind<Host, &DxBindings::Func_ObjMesh_SetAnimation>(
        "ObjMesh_SetAnimation", &DxBindings::Func_ObjMesh_SetAnimation
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjMesh_SetCoordinate2D>(
        "ObjMesh_SetCoordinate2D", &DxBindings::Func_ObjMesh_SetCoordinate2D
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjMesh_GetPath>("ObjMesh_GetPath", &DxBindings::Func_ObjMesh_GetPath),
      DxAdapter::bind<Host, &DxBindings::Func_ObjText_Create>("ObjText_Create", &DxBindings::Func_ObjText_Create),
      DxAdapter::bind<Host, &DxBindings::Func_ObjText_SetText>("ObjText_SetText", &DxBindings::Func_ObjText_SetText),
      DxAdapter::bind<Host, &DxBindings::Func_ObjText_SetFontType>(
        "ObjText_SetFontType", &DxBindings::Func_ObjText_SetFontType
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjText_SetFontSize>(
        "ObjText_SetFontSize", &DxBindings::Func_ObjText_SetFontSize
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjText_SetFontBold>(
        "ObjText_SetFontBold", &DxBindings::Func_ObjText_SetFontBold
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjText_SetFontColorTop>(
        "ObjText_SetFontColorTop", &DxBindings::Func_ObjText_SetFontColorTop
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjText_SetFontColorBottom>(
        "ObjText_SetFontColorBottom", &DxBindings::Func_ObjText_SetFontColorBottom
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjText_SetFontBorderWidth>(
        "ObjText_SetFontBorderWidth", &DxBindings::Func_ObjText_SetFontBorderWidth
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjText_SetFontBorderType>(
        "ObjText_SetFontBorderType", &DxBindings::Func_ObjText_SetFontBorderType
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjText_SetFontBorderColor>(
        "ObjText_SetFontBorderColor", &DxBindings::Func_ObjText_SetFontBorderColor
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjText_SetMaxWidth>(
        "ObjText_SetMaxWidth", &DxBindings::Func_ObjText_SetMaxWidth
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjText_SetMaxHeight>(
        "ObjText_SetMaxHeight", &DxBindings::Func_ObjText_SetMaxHeight
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjText_SetLinePitch>(
        "ObjText_SetLinePitch", &DxBindings::Func_ObjText_SetLinePitch
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjText_SetSidePitch>(
        "ObjText_SetSidePitch", &DxBindings::Func_ObjText_SetSidePitch
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjText_SetVertexColor>(
        "ObjText_SetVertexColor", &DxBindings::Func_ObjText_SetVertexColor
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjText_SetTransCenter>(
        "ObjText_SetTransCenter", &DxBindings::Func_ObjText_SetTransCenter
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjText_SetAutoTransCenter>(
        "ObjText_SetAutoTransCenter", &DxBindings::Func_ObjText_SetAutoTransCenter
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjText_SetHorizontalAlignment>(
        "ObjText_SetHorizontalAlignment", &DxBindings::Func_ObjText_SetHorizontalAlignment
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjText_SetSyntacticAnalysis>(
        "ObjText_SetSyntacticAnalysis", &DxBindings::Func_ObjText_SetSyntacticAnalysis
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjText_GetTextLength>(
        "ObjText_GetTextLength", &DxBindings::Func_ObjText_GetTextLength
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjText_GetTextLengthCU>(
        "ObjText_GetTextLengthCU", &DxBindings::Func_ObjText_GetTextLengthCU
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjText_GetTextLengthCUL>(
        "ObjText_GetTextLengthCUL", &DxBindings::Func_ObjText_GetTextLengthCUL
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjText_GetTotalWidth>(
        "ObjText_GetTotalWidth", &DxBindings::Func_ObjText_GetTotalWidth
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjText_GetTotalHeight>(
        "ObjText_GetTotalHeight", &DxBindings::Func_ObjText_GetTotalHeight
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjSound_Create>("ObjSound_Create", &DxBindings::Func_ObjSound_Create),
      DxAdapter::bind<Host, &DxBindings::Func_ObjSound_Load>("ObjSound_Load", &DxBindings::Func_ObjSound_Load),
      DxAdapter::bind<Host, &DxBindings::Func_ObjSound_Play>("ObjSound_Play", &DxBindings::Func_ObjSound_Play),
      DxAdapter::bind<Host, &DxBindings::Func_ObjSound_Stop>("ObjSound_Stop", &DxBindings::Func_ObjSound_Stop),
      DxAdapter::bind<Host, &DxBindings::Func_ObjSound_SetVolumeRate>(
        "ObjSound_SetVolumeRate", &DxBindings::Func_ObjSound_SetVolumeRate
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjSound_SetPanRate>(
        "ObjSound_SetPanRate", &DxBindings::Func_ObjSound_SetPanRate
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjSound_SetFade>("ObjSound_SetFade", &DxBindings::Func_ObjSound_SetFade),
      DxAdapter::bind<Host, &DxBindings::Func_ObjSound_SetLoopEnable>(
        "ObjSound_SetLoopEnable", &DxBindings::Func_ObjSound_SetLoopEnable
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjSound_SetLoopTime>(
        "ObjSound_SetLoopTime", &DxBindings::Func_ObjSound_SetLoopTime
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjSound_SetLoopSampleCount>(
        "ObjSound_SetLoopSampleCount", &DxBindings::Func_ObjSound_SetLoopSampleCount
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjSound_SetRestartEnable>(
        "ObjSound_SetRestartEnable", &DxBindings::Func_ObjSound_SetRestartEnable
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjSound_SetSoundDivision>(
        "ObjSound_SetSoundDivision", &DxBindings::Func_ObjSound_SetSoundDivision
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjSound_IsPlaying>(
        "ObjSound_IsPlaying", &DxBindings::Func_ObjSound_IsPlaying
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjSound_GetVolumeRate>(
        "ObjSound_GetVolumeRate", &DxBindings::Func_ObjSound_GetVolumeRate
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjFile_Create>("ObjFile_Create", &DxBindings::Func_ObjFile_Create),
      DxAdapter::bind<Host, &DxBindings::Func_ObjFile_Open>("ObjFile_Open", &DxBindings::Func_ObjFile_Open),
      DxAdapter::bind<Host, &DxBindings::Func_ObjFile_OpenNW>("ObjFile_OpenNW", &DxBindings::Func_ObjFile_OpenNW),
      DxAdapter::bind<Host, &DxBindings::Func_ObjFile_Store>("ObjFile_Store", &DxBindings::Func_ObjFile_Store),
      DxAdapter::bind<Host, &DxBindings::Func_ObjFile_GetSize>("ObjFile_GetSize", &DxBindings::Func_ObjFile_GetSize),
      DxAdapter::bind<Host, &DxBindings::Func_ObjFileT_GetLineCount>(
        "ObjFileT_GetLineCount", &DxBindings::Func_ObjFileT_GetLineCount
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjFileT_GetLineText>(
        "ObjFileT_GetLineText", &DxBindings::Func_ObjFileT_GetLineText
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjFileT_SplitLineText>(
        "ObjFileT_SplitLineText", &DxBindings::Func_ObjFileT_SplitLineText
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjFileT_AddLine>("ObjFileT_AddLine", &DxBindings::Func_ObjFileT_AddLine),
      DxAdapter::bind<Host, &DxBindings::Func_ObjFileT_ClearLine>(
        "ObjFileT_ClearLine", &DxBindings::Func_ObjFileT_ClearLine
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjFileB_SetByteOrder>(
        "ObjFileB_SetByteOrder", &DxBindings::Func_ObjFileB_SetByteOrder
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjFileB_SetCharacterCode>(
        "ObjFileB_SetCharacterCode", &DxBindings::Func_ObjFileB_SetCharacterCode
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjFileB_GetPointer>(
        "ObjFileB_GetPointer", &DxBindings::Func_ObjFileB_GetPointer
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjFileB_Seek>("ObjFileB_Seek", &DxBindings::Func_ObjFileB_Seek),
      DxAdapter::bind<Host, &DxBindings::Func_ObjFileB_ReadBoolean>(
        "ObjFileB_ReadBoolean", &DxBindings::Func_ObjFileB_ReadBoolean
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjFileB_ReadByte>(
        "ObjFileB_ReadByte", &DxBindings::Func_ObjFileB_ReadByte
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjFileB_ReadShort>(
        "ObjFileB_ReadShort", &DxBindings::Func_ObjFileB_ReadShort
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjFileB_ReadInteger>(
        "ObjFileB_ReadInteger", &DxBindings::Func_ObjFileB_ReadInteger
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjFileB_ReadLong>(
        "ObjFileB_ReadLong", &DxBindings::Func_ObjFileB_ReadLong
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjFileB_ReadFloat>(
        "ObjFileB_ReadFloat", &DxBindings::Func_ObjFileB_ReadFloat
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjFileB_ReadDouble>(
        "ObjFileB_ReadDouble", &DxBindings::Func_ObjFileB_ReadDouble
      ),
      DxAdapter::bind<Host, &DxBindings::Func_ObjFileB_ReadString>(
        "ObjFileB_ReadString", &DxBindings::Func_ObjFileB_ReadString
      ),
    };
  }
};
}  // namespace engine::script
