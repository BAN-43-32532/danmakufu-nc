module dnc.engine.graphics;
import std;
import dnc.engine.graphics.builtin;
import dnc.engine.graphics.shader;

namespace engine::graphics {
namespace {
// D3DCompile SM5, strictness enabled, then shader::detail::translate_builtin.
// Include all DNC_PATH variants and reject stale bundles after a source change.
consteval auto source_id() -> std::uint64_t {
  std::uint64_t hash{14695981039346656037ULL};
  for (char c: builtin::source) hash = (hash ^ static_cast<unsigned char>(c)) * 1099511628211ULL;
  return hash;
}

static_assert(source_id() == 0x62d2c95d17b9f07dULL);

// clang-format off
constexpr auto vs_main=std::bit_cast<std::array<std::uint32_t,1277>>(std::array<unsigned char,5108>{
#embed "spirv/vs_main.spv"
});
// clang-format on
// clang-format off
constexpr auto vs_sprite=std::bit_cast<std::array<std::uint32_t,3769>>(std::array<unsigned char,15076>{
#embed "spirv/vs_sprite.spv"
});
// clang-format on
// clang-format off
constexpr auto vs_mesh=std::bit_cast<std::array<std::uint32_t,1102>>(std::array<unsigned char,4408>{
#embed "spirv/vs_mesh.spv"
});
// clang-format on
// clang-format off
constexpr auto vs_present=std::bit_cast<std::array<std::uint32_t,610>>(std::array<unsigned char,2440>{
#embed "spirv/vs_present.spv"
});
// clang-format on
// clang-format off
constexpr auto ps_main=std::bit_cast<std::array<std::uint32_t,34897>>(std::array<unsigned char,139588>{
#embed "spirv/ps_main.spv"
});
// clang-format on
// clang-format off
constexpr auto ps_skin=std::bit_cast<std::array<std::uint32_t,27197>>(std::array<unsigned char,108788>{
#embed "spirv/ps_skin.spv"
});
// clang-format on
// clang-format off
constexpr auto ps_present=std::bit_cast<std::array<std::uint32_t,38355>>(std::array<unsigned char,153420>{
#embed "spirv/ps_present.spv"
});
// clang-format on
// clang-format off
constexpr auto ps_simple=std::bit_cast<std::array<std::uint32_t,16791>>(std::array<unsigned char,67164>{
#embed "spirv/ps_simple.spv"
});
// clang-format on
// clang-format off
constexpr auto ps_filtered=std::bit_cast<std::array<std::uint32_t,36490>>(std::array<unsigned char,145960>{
#embed "spirv/ps_filtered.spv"
});
// clang-format on
// clang-format off
constexpr auto ps_object=std::bit_cast<std::array<std::uint32_t,13440>>(std::array<unsigned char,53760>{
#embed "spirv/ps_object.spv"
});
// clang-format on
}  // namespace

auto builtin_stage(unsigned index, std::vector<shader::ShaderInterface>& fields) -> std::span<std::uint32_t const> {
  switch (index) {
  case 0u:
    fields = {
      {   "POSITION", 0u, 0u,  7u, 0u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {   "TEXCOORD", 0u, 1u,  3u, 1u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {      "COLOR", 0u, 2u, 15u, 2u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {"SV_POSITION", 0u, 0u, 15u, 0u,          0u, static_cast<shader::scalar_type>(0), false},
      {   "TEXCOORD", 0u, 1u,  3u, 0u, 4294967295u, static_cast<shader::scalar_type>(0), false},
      {   "TEXCOORD", 2u, 1u,  4u, 2u, 4294967295u, static_cast<shader::scalar_type>(0), false},
      {      "COLOR", 0u, 2u, 15u, 8u, 4294967295u, static_cast<shader::scalar_type>(0), false},
      {   "TEXCOORD", 1u, 3u,  1u, 1u, 4294967295u, static_cast<shader::scalar_type>(2), false},
      {   "TEXCOORD", 3u, 4u, 15u, 3u, 4294967295u, static_cast<shader::scalar_type>(0), false},
    };
    return vs_main;
  case 1u:
    fields = {
      {"SV_VERTEXID", 0u, 0u,  1u, 0u,         42u, static_cast<shader::scalar_type>(2),  true},
      {   "POSITION", 0u, 1u,  7u, 1u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {   "TEXCOORD", 0u, 2u,  3u, 2u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {   "TEXCOORD", 1u, 3u,  7u, 3u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {   "TEXCOORD", 2u, 4u, 15u, 4u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {      "COLOR", 0u, 5u, 15u, 5u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {   "TEXCOORD", 3u, 6u,  1u, 6u, 4294967295u, static_cast<shader::scalar_type>(2),  true},
      {      "COLOR", 1u, 7u, 15u, 7u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {"SV_POSITION", 0u, 0u, 15u, 0u,          0u, static_cast<shader::scalar_type>(0), false},
      {   "TEXCOORD", 0u, 1u,  3u, 0u, 4294967295u, static_cast<shader::scalar_type>(0), false},
      {   "TEXCOORD", 2u, 1u,  4u, 2u, 4294967295u, static_cast<shader::scalar_type>(0), false},
      {      "COLOR", 0u, 2u, 15u, 8u, 4294967295u, static_cast<shader::scalar_type>(0), false},
      {   "TEXCOORD", 1u, 3u,  1u, 1u, 4294967295u, static_cast<shader::scalar_type>(2), false},
      {   "TEXCOORD", 3u, 4u, 15u, 3u, 4294967295u, static_cast<shader::scalar_type>(0), false},
    };
    return vs_sprite;
  case 2u:
    fields = {
      {   "POSITION", 0u, 0u,  7u, 0u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {   "TEXCOORD", 0u, 1u,  3u, 1u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {      "COLOR", 0u, 2u, 15u, 2u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {"SV_POSITION", 0u, 0u, 15u, 0u,          0u, static_cast<shader::scalar_type>(0), false},
      {   "TEXCOORD", 0u, 1u,  3u, 0u, 4294967295u, static_cast<shader::scalar_type>(0), false},
      {   "TEXCOORD", 2u, 1u,  4u, 2u, 4294967295u, static_cast<shader::scalar_type>(0), false},
      {      "COLOR", 0u, 2u, 15u, 8u, 4294967295u, static_cast<shader::scalar_type>(0), false},
      {   "TEXCOORD", 1u, 3u,  1u, 1u, 4294967295u, static_cast<shader::scalar_type>(2), false},
      {   "TEXCOORD", 3u, 4u, 15u, 3u, 4294967295u, static_cast<shader::scalar_type>(0), false},
    };
    return vs_mesh;
  case 3u:
    fields = {
      {"SV_VERTEXID", 0u, 0u,  1u, 0u,         42u, static_cast<shader::scalar_type>(2),  true},
      {"SV_POSITION", 0u, 0u, 15u, 0u,          0u, static_cast<shader::scalar_type>(0), false},
      {   "TEXCOORD", 0u, 1u,  3u, 0u, 4294967295u, static_cast<shader::scalar_type>(0), false},
    };
    return vs_present;
  case 4u:
    fields = {
      {"SV_POSITION", 0u, 0u, 15u, 0u,         15u, static_cast<shader::scalar_type>(0),  true},
      {   "TEXCOORD", 0u, 1u,  3u, 0u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {   "TEXCOORD", 2u, 1u,  4u, 2u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {      "COLOR", 0u, 2u, 15u, 8u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {   "TEXCOORD", 1u, 3u,  1u, 1u, 4294967295u, static_cast<shader::scalar_type>(2),  true},
      {   "TEXCOORD", 3u, 4u, 15u, 3u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {  "SV_TARGET", 0u, 0u, 15u, 0u, 4294967295u, static_cast<shader::scalar_type>(0), false},
    };
    return ps_main;
  case 5u:
    fields = {
      {"SV_POSITION", 0u, 0u, 15u,  0u,         15u, static_cast<shader::scalar_type>(0),  true},
      {      "COLOR", 0u, 1u, 15u,  8u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {   "TEXCOORD", 0u, 2u,  3u,  0u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {        "FOG", 0u, 2u,  4u, 12u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {  "SV_TARGET", 0u, 0u, 15u,  0u, 4294967295u, static_cast<shader::scalar_type>(0), false},
    };
    return ps_skin;
  case 6u:
    fields = {
      {"SV_POSITION", 0u, 0u, 15u, 0u,         15u, static_cast<shader::scalar_type>(0),  true},
      {   "TEXCOORD", 0u, 1u,  3u, 0u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {  "SV_TARGET", 0u, 0u, 15u, 0u, 4294967295u, static_cast<shader::scalar_type>(0), false},
    };
    return ps_present;
  case 7u:
    fields = {
      {"SV_POSITION", 0u, 0u, 15u, 0u,         15u, static_cast<shader::scalar_type>(0),  true},
      {   "TEXCOORD", 0u, 1u,  3u, 0u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {   "TEXCOORD", 2u, 1u,  4u, 2u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {      "COLOR", 0u, 2u, 15u, 8u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {   "TEXCOORD", 1u, 3u,  1u, 1u, 4294967295u, static_cast<shader::scalar_type>(2),  true},
      {   "TEXCOORD", 3u, 4u, 15u, 3u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {  "SV_TARGET", 0u, 0u, 15u, 0u, 4294967295u, static_cast<shader::scalar_type>(0), false},
    };
    return ps_simple;
  case 8u:
    fields = {
      {"SV_POSITION", 0u, 0u, 15u, 0u,         15u, static_cast<shader::scalar_type>(0),  true},
      {   "TEXCOORD", 0u, 1u,  3u, 0u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {   "TEXCOORD", 2u, 1u,  4u, 2u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {      "COLOR", 0u, 2u, 15u, 8u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {   "TEXCOORD", 1u, 3u,  1u, 1u, 4294967295u, static_cast<shader::scalar_type>(2),  true},
      {   "TEXCOORD", 3u, 4u, 15u, 3u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {  "SV_TARGET", 0u, 0u, 15u, 0u, 4294967295u, static_cast<shader::scalar_type>(0), false},
    };
    return ps_filtered;
  case 9u:
    fields = {
      {"SV_POSITION", 0u, 0u, 15u, 0u,         15u, static_cast<shader::scalar_type>(0),  true},
      {   "TEXCOORD", 0u, 1u,  3u, 0u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {   "TEXCOORD", 2u, 1u,  4u, 2u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {      "COLOR", 0u, 2u, 15u, 8u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {   "TEXCOORD", 1u, 3u,  1u, 1u, 4294967295u, static_cast<shader::scalar_type>(2),  true},
      {   "TEXCOORD", 3u, 4u, 15u, 3u, 4294967295u, static_cast<shader::scalar_type>(0),  true},
      {  "SV_TARGET", 0u, 0u, 15u, 0u, 4294967295u, static_cast<shader::scalar_type>(0), false},
    };
    return ps_object;
  default: return {};
  }
}
}  // namespace engine::graphics
