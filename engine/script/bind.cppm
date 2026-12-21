export module dnc.engine.script.bind;
import std;
import dnc.engine.script;
export import dnc.engine.script.dialect;

export namespace engine::script {
[[noreturn]] auto binding_name_too_long() -> void;

struct NameBuffer {
  std::array<char, 64> chars{};
  std::uint8_t         size{};

  constexpr NameBuffer() = default;

  constexpr NameBuffer(std::string_view sv) noexcept {
    if (sv.size() > chars.size()) {
      if consteval {
        binding_name_too_long();
      } else {
        std::abort();
      }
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
    return Effects::unknown();
  if (id != NumericBinding::none && id <= NumericBinding::atan2) return {};
  if (id == NumericBinding::player_x || id == NumericBinding::player_y) return {state};
  if (id == NumericBinding::deleted) return {identity};
  if (id == NumericBinding::shot_a1 || name == "Obj_Delete" || name == "ObjPrim_Create") return {all, all, true, true};
  // Position is backed by motion for projectiles and by geometry for sprites.
  constexpr auto position = Domain(std::to_underlying(motion) | std::to_underlying(geometry));
  if (name == "GetObjectDistance" || name == "GetAngleToPlayer")
    return {Domain(std::to_underlying(position) | std::to_underlying(state))};
  if (name == "ObjMove_GetAngle" || name == "ObjMove_GetSpeed" || name == "ObjMove_GetX" || name == "ObjMove_GetY")
    return {motion};
  if (
    name == "ObjMove_AddPatternA1"
    || name == "ObjMove_AddPatternA2"
    || name == "ObjMove_AddPatternA3"
    || name == "ObjMove_AddPatternA4"
    || name == "ObjMove_AddPatternB1"
    || name == "ObjMove_AddPatternB2"
    || name == "ObjMove_AddPatternB3"
  )
    return {motion, motion, true};
  if (name == "ObjRender_GetBlendType") return {blend};
  if (
    (name == "ObjRender_GetAngleX"
     || name == "ObjRender_GetAngleY"
     || name == "ObjRender_GetAngleZ"
     || name == "ObjRender_GetBlendType"
     || name == "ObjRender_GetScaleX"
     || name == "ObjRender_GetScaleY"
     || name == "ObjRender_GetScaleZ"
     || name == "ObjRender_GetX"
     || name == "ObjRender_GetY"
     || name == "ObjRender_GetZ")
    || (name == "ObjPrim_GetVertexCount" || name == "ObjPrim_GetVertexPosition")
  )
    return {position};
  if (name == "ObjRender_SetX" || name == "ObjRender_SetY" || name == "ObjRender_SetPosition")
    return {position, position};
  if (name == "Obj_GetType") return {identity};
  if (name == "Obj_IsVisible" || name == "Obj_GetRenderPriority" || name == "Obj_GetRenderPriorityI") return {geometry};
  if (name == "Obj_SetVisible" || name == "Obj_SetRenderPriority" || name == "Obj_SetRenderPriorityI")
    return {geometry, geometry};
  if (name == "ObjPrim_SetVertexUVT") return {texture, geometry};
  if (name == "ObjPrim_SetVertexColor" || name == "ObjPrim_SetVertexAlpha") return {geometry, color};
  if (name == "ObjRender_SetRalativeObject") return {identity, geometry, true};
  if (
    name == "ObjPrim_SetVertexCount"
    || name == "ObjPrim_SetVertexPosition"
    || name == "ObjPrim_SetVertexUV"
    || name == "ObjPrim_SetPrimitiveType"
  )
    return {geometry, geometry, name == "ObjPrim_SetVertexCount"};
  if (
    (name == "ObjSprite3D_SetBillboard"
     || name == "ObjSprite3D_SetDestRect"
     || name == "ObjSprite3D_SetSourceDestRect"
     || name == "ObjSprite3D_SetSourceRect")
    || (name == "ObjSpriteList2D_SetDestCenter" || name == "ObjSpriteList2D_SetDestRect" || name == "ObjSpriteList2D_SetSourceRect")
  )
    return {geometry, geometry};
  if (name == "GetTextureWidth" || name == "GetTextureHeight") return {texture, none, true};
  if (
    name == "GetScore"
    || name == "GetGraze"
    || name == "GetPoint"
    || name == "IsReplay"
    || name == "GetCurrentFps"
    || name == "GetStageTime"
    || name == "GetStageTimeF"
    || name == "GetKeyState"
    || name == "GetVirtualKeyState"
    || name == "GetScreenWidth"
    || name == "GetScreenHeight"
    || name == "GetShotCount"
    || name == "GetReplayFps"
    || name == "GetPlayerLife"
    || name == "GetPlayerSpell"
    || name == "GetPlayerPower"
    || name == "GetPlayerState"
    || name == "GetPlayerObjectID"
  )
    return {state};
  if (name == "rand" || name == "AddScore" || name == "AddGraze" || name == "AddPoint") return {state, state};
  if (
    name == "ObjMove_SetAcceleration"
    || name == "ObjMove_SetAngle"
    || name == "ObjMove_SetAngularVelocity"
    || name == "ObjMove_SetDestAtFrame"
    || name == "ObjMove_SetDestAtSpeed"
    || name == "ObjMove_SetDestAtWeight"
    || name == "ObjMove_SetMaxSpeed"
    || name == "ObjMove_SetPosition"
    || name == "ObjMove_SetSpeed"
    || name == "ObjMove_SetX"
    || name == "ObjMove_SetY"
  )
    return {motion, motion, true};
  if (name == "ObjRender_SetColor" || name == "ObjRender_SetColorHSV" || name == "ObjRender_SetAlpha")
    return {color, color};
  if (name == "ObjRender_SetBlendType") return {identity, blend};
  if (
    name == "ObjShader_SetFloat"
    || name == "ObjShader_SetFloatArray"
    || name == "ObjShader_SetMatrix"
    || name == "ObjShader_SetMatrixArray"
    || name == "ObjShader_SetShaderF"
    || name == "ObjShader_SetShaderO"
    || name == "ObjShader_SetTechnique"
    || name == "ObjShader_SetTexture"
    || name == "ObjShader_SetVector"
  )
    return {shader, shader, true};
  if (name == "ObjPrim_SetTexture") return {texture, texture, true};
  if (
    (name == "ObjSprite2D_SetDestCenter" || name == "ObjSprite2D_SetDestRect" || name == "ObjSprite2D_SetSourceRect")
    || name == "ObjRender_SetAngleX"
    || name == "ObjRender_SetAngleXYZ"
    || name == "ObjRender_SetAngleY"
    || name == "ObjRender_SetAngleZ"
    || name == "ObjRender_SetCullingMode"
    || name == "ObjRender_SetFogEnable"
    || name == "ObjRender_SetPermitCamera"
    || name == "ObjRender_SetScaleX"
    || name == "ObjRender_SetScaleXYZ"
    || name == "ObjRender_SetScaleY"
    || name == "ObjRender_SetScaleZ"
    || name == "ObjRender_SetZ"
    || name == "ObjRender_SetZTest"
    || name == "ObjRender_SetZWrite"
  )
    return {geometry, geometry};
  if (name == "Obj_GetValue" || name == "Obj_GetValueD" || name == "Obj_IsValueExists") return {properties};
  if (name == "Obj_DeleteValue") return {properties, properties};
  if (name == "Obj_SetValue") return {properties, properties, true};
  // Named leaves below have been audited independently of their prefixes.
  // Keep storage allocation separate from changing an object's lifetime.
  constexpr std::string_view state_reads[]{
    "GetCameraFocusPermitPriorityI",
    "GetEnemyBossSceneObjectID",
    "GetEventArgument",
    "GetEventType",
    "GetFreePlayerScriptCount",
    "GetItemRenderPriorityI",
    "GetOwnScriptID",
    "GetPackageTime",
    "GetPlayerDownStateFrame",
    "GetPlayerID",
    "GetPlayerInvincibilityFrame",
    "GetPlayerRebirthFrame",
    "GetPlayerRenderPriorityI",
    "GetPlayerScriptID",
    "GetShotDelayRenderBlendType",
    "GetShotRenderPriorityI",
    "GetStageSceneState",
    "GetStgFrameHeight",
    "GetStgFrameLeft",
    "GetStgFrameRenderPriorityMaxI",
    "GetStgFrameRenderPriorityMinI",
    "GetStgFrameTop",
    "GetStgFrameWidth",
    "IsCloseScript",
    "IsCommonDataAreaExists",
    "IsPermitPlayerShot",
    "IsPermitPlayerSpell",
    "IsPlayerLastSpellWait",
    "IsPlayerSpellActive",
    "IsValidReplayIndex",
    "GetAreaCommonData",
    "GetCommonData"
  };
  if (std::ranges::contains(state_reads, name)) return {state};
  if (name == "IsIntersected_Line_Circle") return {};
  if (name == "IntToString") return {none, none, true};
  if (
    name == "GetPlayerSpeed"
    || name == "GetPlayerClip"
    || name == "GetPlayerReplayName"
    || name == "GetMainPackageScriptPath"
  )
    return {state, none, true};
  if (
    name == "ObjShot_GetDamage"
    || name == "ObjShot_GetDelay"
    || name == "ObjShot_GetImageID"
    || name == "ObjShot_GetPenetration"
    || name == "ObjShot_IsSpellResist"
    || name == "ObjLaser_GetLength"
    || name == "ObjLaser_GetRenderWidth"
    || name == "ObjLaser_GetIntersectionWidth"
  )
    return {geometry};
  if (
    name == "ObjShot_SetDamage"
    || name == "ObjShot_SetDelay"
    || name == "ObjShot_SetPenetration"
    || name == "ObjShot_SetSpellResist"
    || name == "ObjLaser_SetLength"
    || name == "ObjLaser_SetRenderWidth"
    || name == "ObjLaser_SetIntersectionWidth"
  )
    return {geometry, geometry};
  if (
    name == "SetAreaCommonData"
    || name == "SetCommonData"
    || name == "DeleteCommonData"
    || name == "DeleteAreaCommonData"
    || name == "CreateCommonDataArea"
  )
    return {state, state, true};
  constexpr std::string_view queries[]{
    "GetShotDataInfoA1",
    "IsIntersected_Obj_Obj",
    "ObjCol_GetIntersectedCount",
    "ObjCol_IsIntersected",
    "ObjEnemyBossScene_GetInfo",
    "ObjEnemy_GetInfo",
    "ObjItem_GetInfo",
    "ObjStLaser_GetAngle"
  };
  if (std::ranges::contains(queries, name)) return {all, none, true};
  constexpr std::string_view state_writes[]{
    "SetForbidPlayerShot",
    "SetForbidPlayerSpell",
    "SetPlayerAutoItemCollectLine",
    "SetPlayerClip",
    "SetPlayerDownStateFrame",
    "SetPlayerInvincibilityFrame",
    "SetPlayerLife",
    "SetPlayerPower",
    "SetPlayerRebirthFrame",
    "SetPlayerRebirthLossFrame",
    "SetPlayerSpeed",
    "SetPlayerSpell",
    "SetShotAutoDeleteClip",
    "SetShotDelayRenderBlendType"
  };
  if (std::ranges::contains(state_writes, name)) return {all, state};
  constexpr std::string_view object_writes[]{
    "ObjCrLaser_SetTipDecrement",
    "ObjEnemyBossScene_SetSpellTimer",
    "ObjEnemy_AddLife",
    "ObjEnemy_SetDamageRate",
    "ObjEnemy_SetLife",
    "ObjItem_SetAutoCollectEnable",
    "ObjItem_SetRenderScoreEnable",
    "ObjLaser_SetGrazeInvalidFrame",
    "ObjLaser_SetInvalidLength",
    "ObjLaser_SetItemDistance",
    "ObjShot_SetAutoDelete",
    "ObjShot_SetDeleteFrame",
    "ObjShot_SetEraseShot",
    "ObjShot_SetGrazeInvalidFrame",
    "ObjShot_SetIntersectionEnable",
    "ObjShot_SetItemChange",
    "ObjShot_SetSpellFactor",
    "ObjSpell_SetDamage",
    "ObjSpell_SetEraseShot",
    "ObjSpell_SetPenetration"
  };
  if (std::ranges::contains(object_writes, name)) return {all, properties};
  if (name == "ObjShot_SetSourceBlendType") return {identity, blend};
  if (name == "ObjStLaser_SetAngle") return {position, position};
  if (
    name == "ObjSpriteList2D_AddVertex"
    || name == "ObjSpriteList2D_CloseVertex"
    || name == "ObjSpriteList2D_ClearVertexCount"
  )
    return {geometry, geometry, true};
  if (
    name == "ToString"
    || name == "itoa"
    || name == "rtoa"
    || name == "rtos"
    || name == "vtos"
    || name == "atoi"
    || name == "ator"
  )
    return {none, none, true};
  constexpr std::string_view creations[]{
    "CreateItemA1",
    "CreateItemA2",
    "CreateItemScore",
    "CreateItemU1",
    "CreateItemU2",
    "ObjItem_Create",
    "ObjItem_Regist",
    "ObjShot_AddShotA1",
    "ObjShot_AddShotA2"
  };
  if (std::ranges::contains(creations, name)) return {all, all, true, true};
  return Effects::unknown();
}

struct ScriptFn {
  DialectMask    dialects{std::to_underlying(Dialect::core)};
  NameBuffer     name{};
  bool           leaf{};
  NumericBinding numeric{NumericBinding::none};

  [[nodiscard]] constexpr auto effects(std::string_view exported) const noexcept -> Effects {
    return api_effects(exported, leaf, numeric);
  }

  constexpr ScriptFn() = default;

  constexpr ScriptFn(
    std::string_view alias,
    bool             is_leaf = false,
    NumericBinding   id      = NumericBinding::none,
    DialectMask      mask    = std::to_underlying(Dialect::core)
  ) noexcept:
    dialects(mask), name(alias), leaf(is_leaf), numeric(id) {}
};

struct ScriptConst {
  DialectMask dialects{std::to_underlying(Dialect::core)};
  NameBuffer  name{};
  constexpr ScriptConst() = default;

  constexpr ScriptConst(std::string_view alias, DialectMask mask = std::to_underlying(Dialect::core)) noexcept:
    dialects(mask), name(alias) {}
};
}  // namespace engine::script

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
  constexpr auto attr  = std::meta::extract<ScriptFn>(std::meta::annotations_of_with_type(fn, ^^ScriptFn).front());
  auto           entry = Adapter::template make<
    Host,
    &[:fn:], typename
     [:std::meta::return_type_of(fn):], typename
     [:std::meta::type_of(params[I]):]...>(static_binding_name<fn, attr.name>(), attr);
  if constexpr (requires { entry.dialects; }) entry.dialects = attr.dialects;
  return entry;
}

export template<class Enum, class Entry, auto MakeFn>
consteval auto collect_constants() {
  static constexpr auto           items = std::define_static_array(std::meta::enumerators_of(^^Enum));
  std::array<Entry, items.size()> result{};
  std::size_t                     index{};
  template for (constexpr auto item: items) {
    constexpr ScriptConst attr = [] consteval {
      auto const attrs = std::meta::annotations_of_with_type(item, ^^ScriptConst);
      return attrs.empty() ? ScriptConst{} : std::meta::extract<ScriptConst>(attrs.front());
    }();
    result[index++] =
      MakeFn(static_binding_name<item, attr.name>(), std::integral_constant<int, static_cast<int>([:item:])>{});
    if constexpr (requires(Entry e) { e.dialects; }) result[index - 1].dialects = attr.dialects;
  }
  return result;
}

export template<class Host, class Adapter>
consteval auto collect_bindings() {
  static constexpr auto                                 functions = annotated_functions<Host>();
  std::array<typename Adapter::Entry, functions.size()> result{};
  std::size_t                                           index{};
  template for (constexpr auto fn: functions) {
    constexpr auto count = std::meta::parameters_of(fn).size();
    result[index++]      = binding_entry<Host, Adapter, fn>(std::make_index_sequence<count>{});
  }
  return result;
}

export template<class Entry, std::size_t N>
struct BindingSet {
  std::array<Entry, N> storage{};
  std::size_t          count{};

  constexpr auto begin() const noexcept { return storage.begin(); }

  constexpr auto end() const noexcept { return begin() + count; }

  constexpr auto size() const noexcept -> std::size_t { return count; }

  constexpr auto data() const noexcept { return storage.data(); }

  constexpr auto operator[](std::size_t i) const noexcept -> Entry const& { return storage[i]; }
};

export template<class Host, class Adapter>
consteval auto collect_bindings(DialectMask enabled) {
  static constexpr auto                                 functions = annotated_functions<Host>();
  BindingSet<typename Adapter::Entry, functions.size()> result{};
  template for (constexpr auto fn: functions) {
    constexpr auto attr  = std::meta::extract<ScriptFn>(std::meta::annotations_of_with_type(fn, ^^ScriptFn).front());
    constexpr auto count = std::meta::parameters_of(fn).size();
    if (enabled & attr.dialects)
      result.storage[result.count++] = binding_entry<Host, Adapter, fn>(std::make_index_sequence<count>{});
  }
  return result;
}
}  // namespace engine::script
