module;
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>
export module dnh.engine.shader;

export namespace engine::shader {
using bytecode = std::vector<std::byte>;

enum class scalar_type : std::uint8_t { float_type, int_type, uint_type, bool_type };

enum class ShaderStage : std::uint8_t { vertex, pixel };
enum class DescriptorKind : std::uint8_t { uniform_buffer, sampled_image, sampler };
enum class TranslationError : std::uint8_t { malformed_dxbc, unsupported, invalid_spirv };

struct ShaderError {
  TranslationError code{};
  std::size_t      word_offset{};
  std::uint32_t    opcode{};
  std::string      message;
};

struct ResourceBinding {
  DescriptorKind kind{};
  std::uint32_t  slot{}, set{}, binding{}, bytes{};
};

struct ShaderInterface {
  std::string   semantic;
  std::uint32_t index{}, reg{}, mask{}, location{}, builtin{UINT32_MAX};
  scalar_type   type{};
  bool          input{};
};

struct SpirvModule {
  ShaderStage                  stage{};
  std::vector<std::uint32_t>   words, opcodes;
  std::vector<ResourceBinding> bindings;
  std::vector<ShaderInterface> interfaces;
};

[[nodiscard]] auto translate_dxbc(std::span<std::byte const> bytes) -> std::expected<SpirvModule, ShaderError>;
[[nodiscard]] auto validate_spirv(std::span<std::uint32_t const> words) -> std::expected<void, ShaderError>;

struct Constant {
  std::string   name;
  std::uint32_t offset{}, size{}, rows{}, columns{}, elements{};
  bool          row_major{};
  scalar_type   type{};

  // A script passes floats even when the shader declares integral components.
  auto set_float(std::size_t relative, std::span<std::byte> bytes, float value) const -> void {
    if (offset > bytes.size() || size > bytes.size() - offset || relative > size || size - relative < 4) return;
    std::uint32_t word{};
    switch (type) {
    case scalar_type::float_type: word = std::bit_cast<std::uint32_t>(value); break;
    case scalar_type::int_type:
      if (!std::isnan(value))
        word = static_cast<std::uint32_t>(
          value >= 2147483648.f    ? INT32_MAX
          : value <= -2147483648.f ? INT32_MIN
                                   : static_cast<std::int32_t>(value)
        );
      break;
    case scalar_type::uint_type:
      if (value > 0) word = value >= 4294967296.f ? UINT32_MAX : static_cast<std::uint32_t>(value);
      break;
    case scalar_type::bool_type: word = value != 0.f ? 1u : 0u; break;
    }
    std::memcpy(bytes.data() + offset + relative, &word, sizeof(word));
  }
};

struct Texture {
  std::string   name;
  std::uint32_t slot{};
};
enum class address_mode : std::uint8_t { wrap, mirror, clamp };

struct Sampler {
  address_mode u{address_mode::wrap}, v{address_mode::wrap};
  bool         min_linear{true}, mag_linear{true}, mip_linear{}, mip_enabled{};
};

struct Pass {
  std::string           name;
  bytecode              vertex, pixel, defaults;
  std::uint32_t         cbuffer_size{};
  std::vector<Constant> constants;
  std::vector<Texture>  textures;
};

struct Technique {
  std::string       name;
  std::vector<Pass> passes;
};

struct Program {
  std::array<Sampler, 8> samplers{};
  std::vector<Technique> techniques;
};

struct Diagnostics {
  std::string translated, warnings;
};

auto compile(std::string_view source, Diagnostics* diagnostics = nullptr) -> std::expected<Program, std::string>;
}  // namespace engine::shader
