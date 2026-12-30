module;
#include <spirv_cross_c.h>
module dnc.vendor.spirv_cross;
import std;

extern "C" spvc_result spvc_resource_name(spvc_compiler, SpvId, char const*) noexcept;

namespace cross {
namespace {
// GLSL 330 and ES 300 lack textureQueryLevels. Materialize the actual mip counts
// of the bound surfaces as standalone uniforms in the GL copy of the module.
using Words = std::vector<std::uint32_t>;

auto bind_levels(std::span<std::uint32_t const> input) -> Words {
  if (input.size() < 5) return {};
  Words                                  code(input.begin(), input.end()), names, globals;
  std::unordered_map<unsigned, unsigned> images, slots, variables;
  auto                                   annotation = 0uz, body = 0uz;
  auto                                   pointer = 0u;
  for (auto pos = 5uz; pos < code.size();) {
    auto const n = code[pos] >> 16, op = code[pos] & 65535;
    if (!n || n > code.size() - pos) return {};
    auto* a = code.data() + pos;
    if (!annotation && (op == 71 || op == 72 || op == 19)) annotation = pos;
    if (!body && op == 54) body = pos;
    if (op == 71 && n == 4 && a[2] == 33) slots[a[1]] = a[3];
    if (op == 61 && n >= 4) images[a[2]] = a[3];
    if (op == 106 && n == 4) {
      if (!images.contains(a[3]) || !slots.contains(images[a[3]]) || code[3] >= 0x3ffff0u) return {};
      auto const binding = slots[images[a[3]]];
      auto const slot    = binding == 24 ? 8u : binding - 2;
      if (slot > 8) return {};
      if (!pointer) {
        pointer = code[3]++;
        globals.append_range(std::array{0x40020u, pointer, 0u, a[1]});
      }
      auto& id = variables[slot];
      if (!id) {
        id = code[3]++;
        globals.append_range(std::array{0x4003bu, pointer, id, 0u});
        auto const name = std::format("dncLevels{}", slot);
        names.append_range(std::array{0x50005u, id, 0u, 0u, 0u});
        std::ranges::copy(name, reinterpret_cast<char*>(names.data() + names.size() - 3));
      }
      a[0] = 0x4003d;
      a[3] = id;
    }
    pos += n;
  }
  if (!body || !annotation || globals.empty()) return {};
  code.insert_range(code.begin() + static_cast<std::ptrdiff_t>(body), globals);
  code.insert_range(code.begin() + static_cast<std::ptrdiff_t>(annotation), names);
  return code;
}
}  // namespace

auto spirv_to_glsl(std::span<std::uint32_t const> words, GlslTarget target) -> std::expected<std::string, std::string> {
  bool const   es    = target == GlslTarget::es_300;
  auto const   label = es ? "WebGL 2" : "OpenGL 3.3";
  spvc_context context{};
  if (spvc_context_create(&context) != SPVC_SUCCESS)
    return std::unexpected(std::format("{}: SPIRV-Cross context allocation failed", label));
  std::unique_ptr<spvc_context_s, decltype(&spvc_context_destroy)> owner{context, spvc_context_destroy};
  auto                                                             fail = [&](std::string_view phase) {
    return std::unexpected(std::format("{} {}: {}", label, phase, spvc_context_get_last_error_string(context)));
  };
  auto const adjusted = bind_levels(words);
  if (!adjusted.empty()) words = adjusted;
  spvc_parsed_ir        ir{};
  spvc_compiler         compiler{};
  spvc_compiler_options options{};
  if (
    spvc_context_parse_spirv(context, words.data(), words.size(), &ir) != SPVC_SUCCESS
    || spvc_context_create_compiler(context, SPVC_BACKEND_GLSL, ir, SPVC_CAPTURE_MODE_TAKE_OWNERSHIP, &compiler)
         != SPVC_SUCCESS
  )
    return fail("SPIR-V");
  auto const vertex = spvc_compiler_get_execution_model(compiler) == SpvExecutionModelVertex;
  if (
    spvc_compiler_create_compiler_options(compiler, &options) != SPVC_SUCCESS
    || spvc_compiler_options_set_uint(options, SPVC_COMPILER_OPTION_GLSL_VERSION, es ? 300u : 330u) != SPVC_SUCCESS
    || spvc_compiler_options_set_bool(options, SPVC_COMPILER_OPTION_GLSL_ES, es) != SPVC_SUCCESS
    || spvc_compiler_options_set_bool(options, SPVC_COMPILER_OPTION_GLSL_ENABLE_420PACK_EXTENSION, false)
         != SPVC_SUCCESS
    || spvc_compiler_options_set_bool(options, SPVC_COMPILER_OPTION_GLSL_ES_DEFAULT_FLOAT_PRECISION_HIGHP, true)
         != SPVC_SUCCESS
    || spvc_compiler_options_set_bool(options, SPVC_COMPILER_OPTION_GLSL_ES_DEFAULT_INT_PRECISION_HIGHP, true)
         != SPVC_SUCCESS
    || spvc_compiler_options_set_bool(options, SPVC_COMPILER_OPTION_FIXUP_DEPTH_CONVENTION, vertex) != SPVC_SUCCESS
    || spvc_compiler_install_compiler_options(compiler, options) != SPVC_SUCCESS
  )
    return fail("GLSL options");
  spvc_resources resources{};
  if (spvc_compiler_create_shader_resources(compiler, &resources) != SPVC_SUCCESS) return fail("resources");
  for (auto kind:
       {SPVC_RESOURCE_TYPE_UNIFORM_BUFFER, SPVC_RESOURCE_TYPE_STAGE_INPUT, SPVC_RESOURCE_TYPE_STAGE_OUTPUT}) {
    spvc_reflected_resource const* list{};
    std::size_t                    count{};
    if (spvc_resources_get_resource_list_for_type(resources, kind, &list, &count) != SPVC_SUCCESS)
      return fail("resource list");
    for (auto const& r: std::span{list, count}) {
      bool const block = kind == SPVC_RESOURCE_TYPE_UNIFORM_BUFFER;
      auto const index =
        spvc_compiler_get_decoration(compiler, r.id, block ? SpvDecorationBinding : SpvDecorationLocation);
      auto name =
        block ? std::format("{}{}", index ? "UserParams" : "DncScene", vertex ? "VS" : "PS")
              : std::format(
                  "dnc{}{}", vertex == (kind == SPVC_RESOURCE_TYPE_STAGE_INPUT) ? (vertex ? "In" : "Out") : "V", index
                );
      if (spvc_resource_name(compiler, block ? r.base_type_id : r.id, name.c_str()) != SPVC_SUCCESS)
        return fail("interface name");
    }
  }
  spvc_variable_id                   dummy{};
  spvc_combined_image_sampler const* pairs{};
  std::size_t                        count{};
  if (
    spvc_compiler_build_dummy_sampler_for_combined_images(compiler, &dummy) != SPVC_SUCCESS
    || spvc_compiler_build_combined_image_samplers(compiler) != SPVC_SUCCESS
    || spvc_compiler_get_combined_image_samplers(compiler, &pairs, &count) != SPVC_SUCCESS
  )
    return fail("combined samplers");
  for (auto const& pair: std::span{pairs, count}) {
    auto image   = spvc_compiler_get_decoration(compiler, pair.image_id, SpvDecorationBinding);
    auto slot    = image == 24 ? 8u : image - 2;
    auto sampler = pair.sampler_id == dummy
                   ? slot
                   : spvc_compiler_get_decoration(compiler, pair.sampler_id, SpvDecorationBinding) - 10;
    if (slot > 8 || sampler > 8) return fail("invalid effect binding");
    if (
      spvc_resource_name(
        compiler,
        pair.combined_id,
        std::format("dncT{}S{}{}", slot, sampler, pair.sampler_id == dummy ? "Size" : "").c_str()
      )
      != SPVC_SUCCESS
    )
      return fail("sampler name");
  }
  char const* source{};
  if (spvc_compiler_compile(compiler, &source) != SPVC_SUCCESS) return fail("GLSL conversion");
  return std::string{source};
}
}  // namespace cross
