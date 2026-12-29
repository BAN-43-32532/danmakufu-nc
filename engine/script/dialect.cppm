export module dnc.engine.script.dialect;
import std;
import dnc.engine.script;
import dnc.engine.session.presentation;

export namespace engine::script {
enum class DetectedEngine : std::uint8_t { classic, ph3sx_130, ph3sx, zlabel };
// The mask ABI reserves 32 slots, including future dialects.
// NOLINTNEXTLINE(performance-enum-size)
enum class Dialect : std::uint32_t {
  core     = 1U << 0U,
  ph3_woo  = 1U << 1U,
  ph3sx    = 1U << 2U,
  zlabel   = 1U << 3U,
  dnh_012m = 1U << 4U,
  overlay  = 1U << 5U
};
using DialectMask = std::uint32_t;

constexpr auto operator|(Dialect a, Dialect b) noexcept -> DialectMask {
  return std::to_underlying(a) | std::to_underlying(b);
}

constexpr auto operator|(DialectMask a, Dialect b) noexcept -> DialectMask { return a | std::to_underlying(b); }

constexpr auto operator|(Dialect a, DialectMask b) noexcept -> DialectMask { return b | a; }

[[nodiscard]] constexpr auto matches(DialectMask mask, Dialect active) noexcept -> bool {
  return (mask & std::to_underlying(active)) != 0;
}

struct SyntaxFeatures {
  bool script_version_2{}, slash_comments{true}, include_directive{true}, compound_assign{true}, bitwise_ops{},
    ternary_op{}, case_fallthrough{}, typed_declarations{}, c_for_loop{}, hex_bin_oct_literals{}, wait_statement{},
    zlabel_keywords{}, integer_decimal_literals{};

  [[nodiscard]] constexpr auto bits() const noexcept -> std::uint64_t {
    return static_cast<unsigned>(script_version_2)
         | (static_cast<unsigned>(slash_comments) << 1U)
         | (static_cast<unsigned>(include_directive) << 2U)
         | (static_cast<unsigned>(compound_assign) << 3U)
         | (static_cast<unsigned>(bitwise_ops) << 4U)
         | (static_cast<unsigned>(ternary_op) << 5U)
         | (static_cast<unsigned>(case_fallthrough) << 6U)
         | (static_cast<unsigned>(typed_declarations) << 7U)
         | (static_cast<unsigned>(c_for_loop) << 8U)
         | (static_cast<unsigned>(hex_bin_oct_literals) << 9U)
         | (static_cast<unsigned>(wait_statement) << 10U)
         | (static_cast<unsigned>(zlabel_keywords) << 11U)
         | (static_cast<unsigned>(integer_decimal_literals) << 12U);
  }
};
enum class CurrentDirMode : std::uint8_t { included_file, root_script };
enum class LineBreakMode : std::uint8_t { bracket_r, backslash_n };
enum class RngMode : std::uint8_t { woo_std_uniform, ph3_mt_u32, ph3sx_xoshiro256ss };

struct SemanticsConfig {
  CurrentDirMode current_dir{CurrentDirMode::included_file};
  LineBreakMode  line_break{LineBreakMode::bracket_r};
  RngMode        rng{RngMode::woo_std_uniform};
  bool           strict_overlay_conflict{true};
  // The original 0.12m and Woo narrow string split dropped one byte per token.
  bool           split_line_truncates_tail{true};
  bool           legacy_utf16_include_line_count{true};
  bool           typed_int64{}, varargs_and_overload{};
  bool           legacy_multiline_string_line_offset{true};
  bool           restore_event_args{};
  bool           early_ph3sx_delete_event{};
  bool           early_ph3sx_pattern_args{};
  bool           direct_damage_rate{};
  bool           early_ph3sx_int_division{};

  [[nodiscard]] constexpr auto bits() const noexcept -> std::uint64_t {
    return static_cast<unsigned>(current_dir)
         | (static_cast<unsigned>(line_break) << 8U)
         | (static_cast<unsigned>(rng) << 16U)
         | (static_cast<unsigned>(strict_overlay_conflict) << 24U)
         | (static_cast<unsigned>(split_line_truncates_tail) << 25U)
         | (static_cast<unsigned>(legacy_utf16_include_line_count) << 26U)
         | (static_cast<unsigned>(typed_int64) << 27U)
         | (static_cast<unsigned>(varargs_and_overload) << 28U)
         | (static_cast<unsigned>(legacy_multiline_string_line_offset) << 29U)
         | (static_cast<unsigned>(restore_event_args) << 30U)
         | (static_cast<std::uint64_t>(early_ph3sx_delete_event) << 31U)
         | (static_cast<std::uint64_t>(early_ph3sx_pattern_args) << 32U)
         | (static_cast<std::uint64_t>(direct_damage_rate) << 33U)
         | (static_cast<std::uint64_t>(early_ph3sx_int_division) << 34U);
  }
};

struct DialectProfile {
  Dialect         active{Dialect::ph3_woo};
  DialectMask     enabled{Dialect::core | Dialect::ph3_woo};
  SyntaxFeatures  syntax{};
  SemanticsConfig semantics{};

  [[nodiscard]] static constexpr auto ph3_woo_default() noexcept -> DialectProfile { return {}; }

  [[nodiscard]] static constexpr auto dnh_012m_default() noexcept -> DialectProfile {
    DialectProfile profile{};
    profile.active                                    = Dialect::dnh_012m;
    profile.syntax.script_version_2                   = true;
    profile.enabled                                   = Dialect::core | Dialect::dnh_012m;
    profile.semantics.split_line_truncates_tail       = true;
    profile.semantics.legacy_utf16_include_line_count = false;
    return profile;
  }

  [[nodiscard]] static constexpr auto ph3sx_default() noexcept -> DialectProfile {
    DialectProfile profile{};
    profile.active                                        = Dialect::ph3sx;
    profile.semantics.rng                                 = RngMode::ph3sx_xoshiro256ss;
    profile.enabled                                       = Dialect::core | Dialect::ph3sx;
    profile.semantics.split_line_truncates_tail           = false;
    profile.semantics.legacy_utf16_include_line_count     = false;
    profile.semantics.legacy_multiline_string_line_offset = false;
    profile.semantics.restore_event_args                  = true;
    profile.syntax.bitwise_ops                            = true;
    profile.syntax.ternary_op                             = true;
    profile.syntax.typed_declarations                     = true;
    profile.syntax.c_for_loop                             = true;
    profile.syntax.hex_bin_oct_literals                   = true;
    profile.syntax.wait_statement                         = true;
    profile.syntax.integer_decimal_literals               = true;
    profile.semantics.typed_int64                         = true;
    profile.semantics.varargs_and_overload                = true;
    profile.semantics.direct_damage_rate                  = true;
    return profile;
  }

  [[nodiscard]] static constexpr auto ph3sx_130_default() noexcept -> DialectProfile {
    auto profile                               = ph3sx_default();
    profile.syntax.integer_decimal_literals    = false;
    profile.semantics.early_ph3sx_delete_event = true;
    profile.semantics.early_ph3sx_pattern_args = true;
    profile.semantics.direct_damage_rate       = false;
    profile.semantics.early_ph3sx_int_division = true;
    return profile;
  }

  [[nodiscard]] static constexpr auto zlabel_default() noexcept -> DialectProfile {
    auto profile                            = ph3sx_default();
    profile.active                          = Dialect::zlabel;
    profile.enabled                         = Dialect::core | Dialect::ph3sx | Dialect::zlabel;
    profile.syntax.zlabel_keywords          = true;
    profile.syntax.integer_decimal_literals = false;
    return profile;
  }

  [[nodiscard]] auto fingerprint(std::uint64_t seed = 14695981039346656037ULL) const noexcept -> std::uint64_t {
    // Invalidate manifests and IR built before conditional expansion, native scope isolation, and literal typing
    // changes.
    constexpr std::uint64_t      frontend_revision{4};
    std::array<std::uint64_t, 5> fields{
      std::to_underlying(active), enabled, syntax.bits(), semantics.bits(), frontend_revision
    };
    return ::engine::script::fingerprint(std::as_bytes(std::span(fields)), seed);
  }
};

[[nodiscard]] constexpr auto effective_game_mode(presentation::GameMode requested, DetectedEngine detected) noexcept
  -> presentation::GameMode {
  using enum presentation::GameMode;
  if (requested != automatic) return requested;
  if (detected == DetectedEngine::zlabel) return zlabel;
  if (detected == DetectedEngine::ph3sx_130) return ph3sx_130;
  if (detected == DetectedEngine::ph3sx) return ph3sx;
  // Classic automatic mode keeps the original Woo random sequence.
  return woo;
}

[[nodiscard]] constexpr auto
resolve_dialect(presentation::GameMode requested, DetectedEngine detected, std::string_view multiline = "auto") noexcept
  -> DialectProfile {
  auto const mode    = effective_game_mode(requested, detected);
  auto       profile = mode == presentation::GameMode::zlabel    ? DialectProfile::zlabel_default()
                     : mode == presentation::GameMode::ph3sx_130 ? DialectProfile::ph3sx_130_default()
                     : mode == presentation::GameMode::ph3sx     ? DialectProfile::ph3sx_default()
                                                                 : DialectProfile::ph3_woo_default();
  if (mode == presentation::GameMode::ph3) profile.semantics.rng = RngMode::ph3_mt_u32;
  if (multiline == "on" || multiline == "off")
    profile.semantics.legacy_multiline_string_line_offset = multiline == "on";
  return profile;
}

template<class Entry>
struct ApiOverlayEntry {
  Entry       entry;
  bool        allow_override{};
  DialectMask dialects{std::to_underlying(Dialect::core)};
};

template<class Entry>
constexpr auto binding_conflict(Entry const& left, Entry const& right) -> bool {
  return left.name == right.name
      && (left.arguments == right.arguments
          || (left.variadic && left.arguments < right.arguments)
          || (right.variadic && right.arguments < left.arguments));
}

// Resolve into a private table. A rejected extension must leave every slot untouched.
template<class Entry>
[[nodiscard]] auto resolve_bindings(
  std::span<Entry const>                  base,
  std::span<ApiOverlayEntry<Entry> const> overlays,
  DialectProfile const&                   profile
) -> std::expected<std::vector<Entry>, std::string> {
  std::vector<Entry> result;
  result.reserve(base.size() + overlays.size());
  for (auto const& entry: base) {
    if constexpr (requires { entry.dialects; })
      if (!(profile.enabled & entry.dialects)) continue;
    result.push_back(entry);
  }
  for (auto const& spec: overlays) {
    if (!(profile.enabled & spec.dialects)) continue;
    auto const it = std::ranges::find_if(result, [&](auto const& entry) {
      if constexpr (requires {
                      entry.arguments;
                      entry.variadic;
                    })
        return binding_conflict(entry, spec.entry);
      else return entry.name == spec.entry.name;
    });
    if (it == result.end()) result.push_back(spec.entry);
    else if (spec.allow_override) *it = spec.entry;
    else if (profile.semantics.strict_overlay_conflict)
      return std::unexpected("Conflicting script binding: " + std::string(spec.entry.name));
  }
  return result;
}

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
  auto const combine = [](Domain a, Domain b) {
    return std::bit_cast<Domain>(static_cast<std::uint16_t>(std::to_underlying(a) | std::to_underlying(b)));
  };
  constexpr auto position = combine(motion, geometry);
  if (name == "GetObjectDistance" || name == "GetAngleToPlayer") return {combine(position, state)};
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
  if (name == "ObjRender_SetRalativeObject" || name == "ObjRender_SetRelativeObject") return {identity, geometry, true};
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
  constexpr auto state_reads = std::to_array<std::string_view>(
    {"GetCameraFocusPermitPriorityI",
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
     "GetCommonData"}
  );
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
  constexpr auto queries = std::to_array<std::string_view>(
    {"GetShotDataInfoA1",
     "IsIntersected_Obj_Obj",
     "ObjCol_GetIntersectedCount",
     "ObjCol_IsIntersected",
     "ObjEnemyBossScene_GetInfo",
     "ObjEnemy_GetInfo",
     "ObjItem_GetInfo",
     "ObjShot_GetDamageReductionRate",
     "ObjStLaser_GetAngle"}
  );
  if (std::ranges::contains(queries, name)) return {all, none, true};
  constexpr auto state_writes = std::to_array<std::string_view>(
    {"SetForbidPlayerShot",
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
     "SetShotDelayRenderBlendType"}
  );
  if (std::ranges::contains(state_writes, name)) return {all, state};
  constexpr auto object_writes = std::to_array<std::string_view>(
    {"ObjCrLaser_SetTipDecrement",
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
     "ObjShot_SetDamageReductionRate",
     "ObjShot_SetDeleteFrame",
     "ObjShot_SetEraseShot",
     "ObjShot_SetGrazeInvalidFrame",
     "ObjShot_SetIntersectionEnable",
     "ObjShot_SetItemChange",
     "ObjShot_SetSpellFactor",
     "ObjSpell_SetDamage",
     "ObjSpell_SetEraseShot",
     "ObjSpell_SetPenetration"}
  );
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
  constexpr auto creations = std::to_array<std::string_view>(
    {"CreateItemA1",
     "CreateItemA2",
     "CreateItemScore",
     "CreateItemU1",
     "CreateItemU2",
     "ObjItem_Create",
     "ObjItem_Regist",
     "ObjShot_AddShotA1",
     "ObjShot_AddShotA2"}
  );
  if (std::ranges::contains(creations, name)) return {all, all, true, true};
  return Effects::unknown();
}
}  // namespace engine::script
