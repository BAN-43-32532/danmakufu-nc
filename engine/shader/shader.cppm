module;
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <vector>
export module dnh.engine.shader;

export namespace engine::shader {
using bytecode = std::vector<std::byte>;

struct Constant {
  std::string   name;
  std::uint32_t offset{}, size{}, rows{}, columns{}, elements{};
  bool          row_major{};
};

struct Texture {
  std::string   name;
  std::uint32_t slot{};
};
enum class address_mode : std::uint8_t { wrap, mirror, clamp };

struct Sampler {
  address_mode u{address_mode::clamp}, v{address_mode::clamp};
  bool         min_linear{}, mag_linear{}, mip_linear{}, mip_enabled{};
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

auto compile(std::string_view source) -> std::expected<Program, std::string>;
}  // namespace engine::shader
