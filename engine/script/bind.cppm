export module dnc.engine.script.bind;
import std;
import dnc.engine.script;

export namespace engine::script {
[[noreturn]] auto binding_name_too_long() -> void;
struct NameBuffer {
  std::array<char, 64> chars{};
  std::uint8_t         size{};

  constexpr NameBuffer() = default;
  constexpr NameBuffer(std::string_view sv) noexcept {
    if (sv.size() > chars.size()) {
      if consteval { binding_name_too_long(); }
      else { std::abort(); }
    }
    size = static_cast<std::uint8_t>(sv.size());
    std::ranges::copy(sv, chars.begin());
  }
  [[nodiscard]] constexpr auto view() const noexcept -> std::string_view { return {chars.data(), size}; }
  [[nodiscard]] constexpr auto empty() const noexcept -> bool { return size == 0; }
};

// Aliases are resolved once, at registration. Unclassified callbacks never
// acquire a purity or non-reentry guarantee merely from a naming convention.
[[nodiscard]] constexpr auto api_effects(std::string_view name, bool leaf, NumericBinding id) noexcept -> Effects {
  using enum Domain;
  if (!leaf || name.starts_with("NotifyEvent") || name.starts_with("RequestEvent") || name == "@Event")
    return {all, all, true, true, true};
  if (id != NumericBinding::none && id <= NumericBinding::atan2) return {};
  if (id == NumericBinding::player_x || id == NumericBinding::player_y) return {state};
  if (id == NumericBinding::deleted) return {identity};
  if (id == NumericBinding::shot_a1 || name == "Obj_Delete" || name == "ObjPrim_Create")
    return {all, all, true, true};
  // Position is backed by motion for projectiles and by geometry for sprites.
  constexpr auto position = Domain(std::to_underlying(motion) | std::to_underlying(geometry));
  if (name == "GetObjectDistance" || name == "GetAngleToPlayer")
    return {Domain(std::to_underlying(position) | std::to_underlying(state))};
  if (name.starts_with("ObjMove_Get")) return {motion};
  if (name.starts_with("ObjMove_AddPattern")) return {motion, motion, true};
  if (name == "ObjRender_GetBlendType") return {blend};
  if (name.starts_with("ObjRender_Get") || name.starts_with("ObjPrim_GetVertex")) return {position};
  if (name == "ObjRender_SetX" || name == "ObjRender_SetY" || name == "ObjRender_SetPosition")
    return {position, position};
  if (name == "Obj_GetType") return {identity};
  if (name == "Obj_IsVisible" || name == "Obj_GetRenderPriority" || name == "Obj_GetRenderPriorityI")
    return {geometry};
  if (name == "Obj_SetVisible" || name == "Obj_SetRenderPriority" || name == "Obj_SetRenderPriorityI")
    return {geometry, geometry};
  if (name == "ObjPrim_SetVertexUVT") return {texture, geometry};
  if (name == "ObjPrim_SetVertexColor" || name == "ObjPrim_SetVertexAlpha") return {geometry, color};
  if (name == "ObjRender_SetRalativeObject") return {identity, geometry, true};
  if (name.starts_with("ObjPrim_SetVertex") || name == "ObjPrim_SetPrimitiveType")
    return {geometry, geometry, name == "ObjPrim_SetVertexCount"};
  if (name.starts_with("ObjSprite3D_Set") || name.starts_with("ObjSpriteList2D_Set"))
    return {geometry, geometry};
  if (name == "GetTextureWidth" || name == "GetTextureHeight") return {texture, none, true};
  if (name == "GetScore" || name == "GetGraze" || name == "GetPoint" || name == "IsReplay"
      || name == "GetCurrentFps" || name == "GetStageTime" || name == "GetStageTimeF"
      || name == "GetKeyState" || name == "GetVirtualKeyState" || name == "GetScreenWidth"
      || name == "GetScreenHeight" || name == "GetShotCount" || name == "GetReplayFps"
      || name == "GetPlayerLife" || name == "GetPlayerSpell" || name == "GetPlayerPower"
      || name == "GetPlayerState" || name == "GetPlayerObjectID") return {state};
  if (name == "rand" || name == "AddScore" || name == "AddGraze" || name == "AddPoint") return {state, state};
  if (name.starts_with("ObjMove_Set")) return {motion, motion, true};
  if (name == "ObjRender_SetColor" || name == "ObjRender_SetColorHSV" || name == "ObjRender_SetAlpha")
    return {color, color};
  if (name == "ObjRender_SetBlendType") return {identity, blend};
  if (name.starts_with("ObjRender_SetShader") || name.starts_with("ObjShader_Set"))
    return {shader, shader, true};
  if (name == "ObjPrim_SetTexture") return {texture, texture, true};
  if (name.starts_with("ObjSprite2D_Set") || name.starts_with("ObjRender_Set"))
    return {geometry, geometry};
  if (name == "Obj_GetValue" || name == "Obj_GetValueD" || name == "Obj_IsValueExists") return {properties};
  if (name == "Obj_DeleteValue") return {properties, properties};
  if (name == "Obj_SetValue") return {properties, properties, true};
  // A legacy Leaf promises no callback, but may still change world structure.
  return {all, all, true, true};
}

struct ScriptFn {
  NameBuffer     name{};
  bool           leaf{};
  NumericBinding numeric{NumericBinding::none};

  [[nodiscard]] constexpr auto effects(std::string_view exported) const noexcept -> Effects {
    return api_effects(exported, leaf, numeric);
  }

  constexpr ScriptFn() = default;
  constexpr ScriptFn(std::string_view alias, bool is_leaf = false, NumericBinding id = NumericBinding::none) noexcept
    : name(alias), leaf(is_leaf), numeric(id) {}
};

struct ScriptConst {
  NameBuffer name{};
  constexpr ScriptConst() = default;
  constexpr ScriptConst(std::string_view alias) noexcept : name(alias) {}
};
}

namespace engine::script {
template<std::meta::info member, NameBuffer Alias>
consteval auto static_binding_name() -> std::string_view {
  constexpr NameBuffer buf = Alias.empty() ? NameBuffer(std::meta::identifier_of(member)) : Alias;
  return {std::define_static_string(buf.view()), buf.size};
}

template<class Host>
consteval auto annotated_functions() {
  std::vector<std::meta::info> functions;
  for (auto fn: std::meta::members_of(^^Host, std::meta::access_context::unchecked()))
    if (std::meta::is_function(fn) && !std::meta::annotations_of_with_type(fn, ^^ScriptFn).empty())
      functions.push_back(fn);
  return std::define_static_array(functions);
}

template<class Host, class Adapter, std::meta::info fn, std::size_t... I>
consteval auto binding_entry(std::index_sequence<I...>) {
  [[maybe_unused]] static constexpr auto params = std::define_static_array(std::meta::parameters_of(fn));
  constexpr auto attr = std::meta::extract<ScriptFn>(std::meta::annotations_of_with_type(fn, ^^ScriptFn).front());
  return Adapter::template make<Host, &[:fn:], typename [:std::meta::return_type_of(fn):],
                                typename [:std::meta::type_of(params[I]):]...>(
    static_binding_name<fn, attr.name>(), attr);
}

export template<class Enum, class Entry, auto MakeFn>
consteval auto collect_constants() {
  static constexpr auto items = std::define_static_array(std::meta::enumerators_of(^^Enum));
  std::array<Entry, items.size()> result{};
  std::size_t index{};
  template for (constexpr auto item: items) {
    constexpr NameBuffer alias = [] consteval {
      auto const attrs = std::meta::annotations_of_with_type(item, ^^ScriptConst);
      return attrs.empty() ? NameBuffer{} : std::meta::extract<ScriptConst>(attrs.front()).name;
    }();
    result[index++] = MakeFn(static_binding_name<item, alias>(), std::integral_constant<int, static_cast<int>([:item:])>{});
  }
  return result;
}

export template<class Host, class Adapter>
consteval auto collect_bindings() {
  static constexpr auto functions = annotated_functions<Host>();
  std::array<typename Adapter::Entry, functions.size()> result{};
  std::size_t index{};
  template for (constexpr auto fn: functions) {
    constexpr auto count = std::meta::parameters_of(fn).size();
    result[index++] = binding_entry<Host, Adapter, fn>(std::make_index_sequence<count>{});
  }
  return result;
}
}  // namespace engine::script
