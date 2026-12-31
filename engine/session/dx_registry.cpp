module dnc.engine.session.dx;
import std;
import dnc.engine.script.bind;
import dnc.engine.script.dialect;

namespace ranges = std::ranges;

namespace engine::dx {
namespace {
constexpr std::array<script::BindingTrait, 79> dx_traits{
  {
   {"Func_GetKeyState", "", true},
   {"Func_GetVirtualKeyState", "", true},
   {"Func_GetScreenWidth", "", true},
   {"Func_GetScreenHeight", "", true},
   {"Func_GetTextureWidth", "", true},
   {"Func_GetTextureHeight", "", true},
   {"Func_GetObjectDistance", "", true},
   {"Func_Obj_Delete", "", true},
   {"Func_Obj_IsDeleted", "", true, script::NumericBinding::deleted},
   {"Func_Obj_SetVisible", "", true},
   {"Func_Obj_IsVisible", "", true},
   {"Func_Obj_SetRenderPriority", "", true},
   {"Func_Obj_SetRenderPriorityI", "", true, script::NumericBinding::priority},
   {"Func_Obj_GetRenderPriority", "", true},
   {"Func_Obj_GetRenderPriorityI", "", true},
   {"Func_Obj_GetValue", "", true},
   {"Func_Obj_GetValueD", "", true},
   {"Func_Obj_SetValue", "", true},
   {"Func_Obj_DeleteValue", "", true},
   {"Func_Obj_IsValueExists", "", true},
   {"Func_Obj_GetType", "", true},
   {"Func_ObjRender_SetX", "", true, script::NumericBinding::render_x_set},
   {"Func_ObjRender_SetY", "", true, script::NumericBinding::render_y_set},
   {"Func_ObjRender_SetZ", "", true},
   {"Func_ObjRender_SetPosition", "", true, script::NumericBinding::position},
   {"Func_ObjRender_SetAngleX", "", true},
   {"Func_ObjRender_SetAngleY", "", true},
   {"Func_ObjRender_SetAngleZ", "", true},
   {"Func_ObjRender_SetAngleXYZ", "", true},
   {"Func_ObjRender_SetScaleX", "", true},
   {"Func_ObjRender_SetScaleY", "", true},
   {"Func_ObjRender_SetScaleZ", "", true},
   {"Func_ObjRender_SetScaleXYZ", "", true, script::NumericBinding::scale},
   {"Func_ObjRender_SetColor", "", true},
   {"Func_ObjRender_SetColorHSV", "", true},
   {"Func_ObjRender_SetAlpha", "", true, script::NumericBinding::alpha},
   {"Func_ObjRender_SetBlendType", "", true},
   {"Func_ObjRender_GetX", "", true},
   {"Func_ObjRender_GetY", "", true},
   {"Func_ObjRender_GetZ", "", true, script::NumericBinding::render_z},
   {"Func_ObjRender_GetAngleX", "", true},
   {"Func_ObjRender_GetAngleY", "", true},
   {"Func_ObjRender_GetAngleZ", "", true},
   {"Func_ObjRender_GetScaleX", "", true},
   {"Func_ObjRender_GetScaleY", "", true},
   {"Func_ObjRender_GetScaleZ", "", true},
   {"Func_ObjRender_SetZWrite", "", true},
   {"Func_ObjRender_SetZTest", "", true},
   {"Func_ObjRender_SetFogEnable", "", true},
   {"Func_ObjRender_SetCullingMode", "", true},
   {"Func_ObjRender_SetRalativeObject", "", true},
   {"Func_ObjRender_SetPermitCamera", "", true},
   {"Func_ObjRender_GetBlendType", "", true},
   {"Func_ObjShader_SetVector", "", true},
   {"Func_ObjShader_SetFloat", "", true},
   {"Func_ObjPrimitive_Create", "ObjPrim_Create", true},
   {"Func_ObjPrimitive_SetPrimitiveType", "ObjPrim_SetPrimitiveType", true},
   {"Func_ObjPrimitive_SetVertexCount", "ObjPrim_SetVertexCount", true},
   {"Func_ObjPrimitive_SetTexture", "ObjPrim_SetTexture", true},
   {"Func_ObjPrimitive_GetVertexCount", "ObjPrim_GetVertexCount", true},
   {"Func_ObjPrimitive_SetVertexPosition", "ObjPrim_SetVertexPosition", true, script::NumericBinding::vertex},
   {"Func_ObjPrimitive_SetVertexUV", "ObjPrim_SetVertexUV", true},
   {"Func_ObjPrimitive_SetVertexUVT", "ObjPrim_SetVertexUVT", true},
   {"Func_ObjPrimitive_SetVertexColor", "ObjPrim_SetVertexColor", true},
   {"Func_ObjPrimitive_SetVertexAlpha", "ObjPrim_SetVertexAlpha", true},
   {"Func_ObjPrimitive_GetVertexPosition", "ObjPrim_GetVertexPosition", true},
   {"Func_ObjSprite2D_SetSourceRect", "", true},
   {"Func_ObjSprite2D_SetDestRect", "", true},
   {"Func_ObjSprite2D_SetDestCenter", "", true},
   {"Func_ObjSpriteList2D_SetSourceRect", "", true},
   {"Func_ObjSpriteList2D_SetDestRect", "", true},
   {"Func_ObjSpriteList2D_SetDestCenter", "", true},
   {"Func_ObjSpriteList2D_AddVertex", "", true},
   {"Func_ObjSpriteList2D_CloseVertex", "", true},
   {"Func_ObjSpriteList2D_ClearVertexCount", "", true},
   {"Func_ObjSprite3D_SetSourceRect", "", true},
   {"Func_ObjSprite3D_SetDestRect", "", true},
   {"Func_ObjSprite3D_SetSourceDestRect", "", true},
   {"Func_ObjSprite3D_SetBillboard", "", true},
   }
};

constexpr auto entries = script::collect_prefixed_bindings<DxScript, script::DxAdapter, "Func_", dx_traits>();
constexpr auto fixed_constants =
  script::collect_enum_constants<DxScript::DxConstant, script::NativeFunction, [](std::string_view name, auto n) {
  return script::dx_constant<decltype(n)::value>(name);
}>();
// Screen dimensions can change after script compilation. Keep them out of the literal cache.
constexpr auto constants = [] consteval {
  std::array<script::NativeFunction, fixed_constants.size() + 2> table{};
  ranges::copy(fixed_constants, table.begin());
  for (auto const& entry: entries) {
    if (entry.name == "GetScreenWidth" || entry.name == "GetScreenHeight") {
      bool const width{entry.name == "GetScreenWidth"};
      auto&      field{table[fixed_constants.size() + (width ? 0 : 1)]};
      field          = entry;
      field.name     = width ? "SCREEN_WIDTH" : "SCREEN_HEIGHT";
      field.dialects = sx_mask;
    }
  }
  return table;
}();
constexpr auto classic = [](auto const& entry) { return entry.dialects == std::to_underlying(script::Dialect::core); };
static_assert(ranges::count_if(entries, classic) == 222);
static_assert(ranges::count_if(constants, classic) == 175);
static_assert(entries.size() == 450 && constants.size() == 255);
}  // namespace

auto dx_functions() noexcept -> std::span<script::NativeFunction const> { return entries; }

auto register_dx_bindings(DxScript& script) -> void {
  script.add_function<entries>();
  script.add_function<constants>();
}
}  // namespace engine::dx
